#include "Online/Tone3000.h"
#include "Settings/AppSettings.h"

namespace
{
    std::unique_ptr<Tone3000>& instance()
    {
        static std::unique_ptr<Tone3000> t;
        return t;
    }

    String encodeForm (const StringPairArray& form)
    {
        StringArray parts;
        for (int i = 0; i < form.size(); ++i)
            parts.add (URL::addEscapeChars (form.getAllKeys()[i], true) + "=" + URL::addEscapeChars (form.getAllValues()[i], true));
        return parts.joinIntoString ("&");
    }

    String str (const var& v)
    {
        return v.isVoid() || v.isUndefined() ? String() : v.toString();
    }
}

Tone3000& Tone3000::get()
{
    auto& t = instance();
    if (t == nullptr)
        t.reset (new Tone3000());
    return *t;
}

void Tone3000::shutdown()
{
    instance().reset();
}

Tone3000::Tone3000()
{
    auto& s = AppSettings::get();
    accessToken = s.getValue ("t3kAccess", String()).toString();
    refreshToken = s.getValue ("t3kRefresh", String()).toString();
    userName = s.getValue ("t3kUser", String()).toString();
    expiresAtMs = (int64) (double) s.getValue ("t3kExpires", 0.0);
}

Tone3000::~Tone3000()
{
    *alive = false;
    signInCancelled = true;
    pool.removeAllJobs (true, 4000);
}

String Tone3000::apiBase()
{
    const auto custom = AppSettings::get().getValue ("t3kApiBase", String()).toString();
    return custom.isNotEmpty() ? custom : "https://www.tone3000.com/api/v1";
}

void Tone3000::run (std::function<void()> job)
{
    pool.addJob (std::move (job));
}

//==============================================================================
// HTTP (worker thread)

Tone3000::Response Tone3000::request (const String& method, const String& pathOrUrl, const StringPairArray& form, bool withAuth, const File* saveTo)
{
    Response r;
    URL url (pathOrUrl.startsWith ("http") ? pathOrUrl : apiBase() + pathOrUrl);

    String headers = "Accept: application/json\r\nUser-Agent: NeuralChain\r\n";
    if (withAuth)
    {
        const ScopedLock sl (tokenLock);
        headers << "Authorization: Bearer " << accessToken << "\r\n";
    }

    auto params = URL::ParameterHandling::inAddress;
    if (method == "POST")
    {
        url = url.withPOSTData (encodeForm (form));
        headers << "Content-Type: application/x-www-form-urlencoded\r\n";
        params = URL::ParameterHandling::inPostData;
    }

    int status = 0;
    auto stream = url.createInputStream (URL::InputStreamOptions (params)
                                             .withExtraHeaders (headers)
                                             .withConnectionTimeoutMs (20000)
                                             .withStatusCode (&status)
                                             .withNumRedirectsToFollow (5)
                                             .withHttpRequestCmd (method));
    r.status = status;

    if (stream == nullptr)
    {
        r.error = "Could not reach TONE3000 - check the internet connection.";
        return r;
    }

    if (saveTo != nullptr && status >= 200 && status < 300)
    {
        saveTo->getParentDirectory().createDirectory();
        const auto temp = saveTo->getSiblingFile (saveTo->getFileName() + ".part");
        temp.deleteFile();
        const auto expected = stream->getTotalLength();   // -1 when the server does not say
        int64 written = 0;
        bool writeOk = false;
        {
            FileOutputStream out (temp);
            if (! out.openedOk())
            {
                r.error = "Could not write " + saveTo->getFullPathName();
                return r;
            }
            written = out.writeFromInputStream (*stream, -1);
            out.flush();
            writeOk = out.getStatus().wasOk();
        }

        if (! writeOk)
            r.error = "Could not write " + saveTo->getFullPathName() + " (disk full?)";
        else if (written <= 0)
            r.error = "The download was empty.";
        else if (expected > 0 && written != expected)
            r.error = "The download was cut off (" + String (written) + " of " + String (expected)
                      + " bytes) - check the internet connection and try again.";
        else if (! temp.moveFileTo (*saveTo))
            r.error = "Could not write " + saveTo->getFullPathName();

        if (r.error.isNotEmpty())
            temp.deleteFile();
        return r;
    }

    r.body = stream->readEntireStreamAsString();
    return r;
}

Tone3000::Response Tone3000::authed (const String& method, const String& pathOrUrl, const StringPairArray& form, const File* saveTo)
{
    bool expired;
    {
        const ScopedLock sl (tokenLock);
        expired = expiresAtMs > 0 && Time::currentTimeMillis() > expiresAtMs - 60000;
    }
    if (expired)
        refreshTokens();

    auto r = request (method, pathOrUrl, form, true, saveTo);
    if (r.status == 401 && refreshTokens())
        r = request (method, pathOrUrl, form, true, saveTo);
    return r;
}

void Tone3000::storeTokens (const var& json)
{
    {
        const ScopedLock sl (tokenLock);
        accessToken = str (json["access_token"]);
        if (str (json["refresh_token"]).isNotEmpty())
            refreshToken = str (json["refresh_token"]);
        const int expiresIn = (int) json["expires_in"];
        expiresAtMs = expiresIn > 0 ? Time::currentTimeMillis() + (int64) expiresIn * 1000 : 0;
    }

    const auto access = accessToken, refresh = refreshToken;
    const auto expires = expiresAtMs;
    MessageManager::callAsync ([access, refresh, expires]
    {
        auto& s = AppSettings::get();
        s.setValue ("t3kAccess", access);
        s.setValue ("t3kRefresh", refresh);
        s.setValue ("t3kExpires", (double) expires);
        s.save();
    });
}

bool Tone3000::refreshTokens()
{
    String refresh;
    {
        const ScopedLock sl (tokenLock);
        refresh = refreshToken;
    }
    if (refresh.isEmpty())
        return false;

    StringPairArray form;
    form.set ("grant_type", "refresh_token");
    form.set ("refresh_token", refresh);
    form.set ("client_id", clientId);
    const auto r = request ("POST", "/oauth/token", form, false);
    if (r.status != 200)
        return false;

    const auto json = JSON::parse (r.body);
    if (str (json["access_token"]).isEmpty())
        return false;

    storeTokens (json);
    return true;
}

String Tone3000::describeError (const Response& r)
{
    if (r.error.isNotEmpty())                 return r.error;
    if (r.status == 401)                      return "Your TONE3000 sign-in has expired - sign in again.";
    if (r.status == 403)                      return "That tone is private or not available to your account.";
    if (r.status == 404)                      return "That tone no longer exists on TONE3000.";
    if (r.status == 429)                      return "TONE3000 is limiting requests right now - wait a minute and try again.";
    if (r.status >= 500)                      return "TONE3000 is having problems (error " + String (r.status) + ") - try again later.";
    const auto msg = str (JSON::parse (r.body)["error"]);
    return "TONE3000 error " + String (r.status) + (msg.isNotEmpty() ? ": " + msg : String());
}

//==============================================================================
// Sign-in

bool Tone3000::isSignedIn() const
{
    const ScopedLock sl (tokenLock);
    return accessToken.isNotEmpty() || refreshToken.isNotEmpty();
}

String Tone3000::getUserName() const
{
    const ScopedLock sl (tokenLock);
    return userName;
}

void Tone3000::signOut()
{
    cancelSignIn();
    {
        const ScopedLock sl (tokenLock);
        accessToken = refreshToken = userName = {};
        expiresAtMs = 0;
    }
    auto& s = AppSettings::get();
    for (auto key : { "t3kAccess", "t3kRefresh", "t3kUser", "t3kExpires" })
        s.setValue (key, var());
    s.save();
}

void Tone3000::cancelSignIn()
{
    signInCancelled = true;
}

void Tone3000::startSignIn (std::function<void (const String&, const String&)> onCode, std::function<void (bool, const String&)> onDone)
{
    signInCancelled = false;
    auto live = alive;

    run ([this, live, onCode, onDone]
    {
        auto finish = [live, onDone] (bool ok, const String& error)
        {
            MessageManager::callAsync ([live, onDone, ok, error] { if (*live && onDone) onDone (ok, error); });
        };

        StringPairArray form;
        form.set ("client_id", clientId);
        const auto start = request ("POST", "/oauth/device_authorization", form, false);
        const auto json = JSON::parse (start.body);
        const auto deviceCode = str (json["device_code"]);

        if (start.status != 200 || deviceCode.isEmpty())
        {
            finish (false, describeError (start));
            return;
        }

        const auto userCode = str (json["user_code"]);
        auto verify = str (json["verification_uri_complete"]);
        if (verify.isEmpty())
            verify = str (json["verification_uri"]);
        const int expires = jmax (60, (int) json["expires_in"]);
        int interval = jmax (2, (int) json["interval"]);

        MessageManager::callAsync ([live, onCode, userCode, verify] { if (*live && onCode) onCode (userCode, verify); });

        const auto deadline = Time::getMillisecondCounter() + (uint32) expires * 1000u;
        while (Time::getMillisecondCounter() < deadline)
        {
            for (int waited = 0; waited < interval * 10; ++waited)
            {
                if (signInCancelled || ! *live)
                    return;
                Thread::sleep (100);
            }

            StringPairArray poll;
            poll.set ("grant_type", "urn:ietf:params:oauth:grant-type:device_code");
            poll.set ("device_code", deviceCode);
            poll.set ("client_id", clientId);
            const auto r = request ("POST", "/oauth/token", poll, false);
            const auto tokens = JSON::parse (r.body);

            if (r.status == 200 && str (tokens["access_token"]).isNotEmpty())
            {
                storeTokens (tokens);

                // who signed in (shown in the panel)
                const auto me = request ("GET", "/user", {}, true);
                const auto user = JSON::parse (me.body);
                String name = str (user["display_name"]);
                if (name.isEmpty())
                    name = str (user["username"]);
                {
                    const ScopedLock sl (tokenLock);
                    userName = name;
                }
                MessageManager::callAsync ([name] { AppSettings::get().setValue ("t3kUser", name); AppSettings::get().save(); });
                finish (true, {});
                return;
            }

            const auto error = str (tokens["error"]);
            if (error == "authorization_pending")
                continue;
            if (error == "slow_down")
            {
                interval += 5;
                continue;
            }
            if (error == "access_denied") { finish (false, "Sign-in was declined on TONE3000."); return; }
            if (error == "expired_token") { finish (false, "The code expired - start the sign-in again."); return; }
            if (r.error.isNotEmpty() || r.status >= 500) continue;   // a network hiccup: keep polling
            finish (false, describeError (r));
            return;
        }

        finish (false, "The code expired - start the sign-in again.");
    });
}

//==============================================================================
// Catalogue

void Tone3000::search (const Query& q, std::function<void (std::vector<Tone>, int, const String&)> done)
{
    auto live = alive;
    run ([this, live, q, done]
    {
        String path;
        if (q.favourites)
        {
            // your favourites (filtered to this format below; the list endpoint takes one gear at most)
            path = "/tones/favorited?page=" + String (q.page) + "&page_size=50";
            if (q.text.trim().isNotEmpty()) path << "&query=" << URL::addEscapeChars (q.text.trim(), true);
        }
        else
        {
            path = "/tones/search?page=" + String (q.page) + "&page_size=25&format=" + URL::addEscapeChars (q.format, true);
            if (q.text.trim().isNotEmpty()) path << "&query=" << URL::addEscapeChars (q.text.trim(), true);
            else                            path << "&sort=trending";
            if (q.gear.isNotEmpty())        path << "&gears=" << URL::addEscapeChars (q.gear, true);
            if (q.format == "nam" && q.architecture.isNotEmpty())
                path << "&architecture=" << q.architecture;
        }

        const auto r = authed ("GET", path, {});
        std::vector<Tone> tones;
        int pages = 0;
        String error;

        if (r.status == 200)
        {
            const auto json = JSON::parse (r.body);
            pages = (int) json["total_pages"];
            if (auto* list = json["data"].getArray())
                for (auto& t : *list)
                {
                    Tone tone;
                    tone.id = str (t["id"]);
                    tone.title = str (t["title"]);
                    tone.gear = str (t["gear"]);
                    tone.format = str (t["format"]);
                    tone.license = str (t["license"]);
                    tone.url = str (t["url"]);
                    tone.models = (int) t["models_count"];
                    tone.downloads = (int) t["downloads_count"];
                    tone.favourite = (bool) t["is_favorite"];
                    // images: a list of URLs (or of objects with a url)
                    if (auto* imgs = t["images"].getArray(); imgs != nullptr && ! imgs->isEmpty())
                    {
                        const auto& first = imgs->getReference (0);
                        tone.imageUrl = first.isString() ? first.toString() : str (first["url"]);
                    }
                    if (q.favourites && tone.format.isNotEmpty() && tone.format != q.format)
                        continue;   // favourites of the other format (IR vs NAM)
                    const auto& user = t["user"];
                    tone.creator = str (user["display_name"]);
                    if (tone.creator.isEmpty())
                        tone.creator = str (user["username"]);
                    if (tone.id.isNotEmpty())
                        tones.push_back (tone);
                }
        }
        else
        {
            error = describeError (r);
        }

        MessageManager::callAsync ([live, done, tones, pages, error] { if (*live && done) done (tones, pages, error); });
    });
}

void Tone3000::listModels (const String& toneId, const String& architecture, std::function<void (std::vector<Model>, const String&)> done)
{
    auto live = alive;
    run ([this, live, toneId, architecture, done]
    {
        String path = "/models?tone_id=" + URL::addEscapeChars (toneId, true) + "&page_size=100";
        if (architecture.isNotEmpty())
            path << "&architecture=" << architecture;

        const auto r = authed ("GET", path, {});
        std::vector<Model> models;
        String error;

        if (r.status == 200)
        {
            const auto json = JSON::parse (r.body);   // keep it alive while reading the list
            if (auto* list = json["data"].getArray())
                for (auto& m : *list)
                {
                    Model model;
                    model.id = str (m["id"]);
                    model.name = str (m["name"]);
                    model.url = str (m["model_url"]);
                    model.size = str (m["size"]);
                    model.architecture = (int) m["architecture_version"];
                    if (model.url.isNotEmpty())
                        models.push_back (model);
                }
        }
        else
        {
            error = describeError (r);
        }

        MessageManager::callAsync ([live, done, models, error] { if (*live && done) done (models, error); });
    });
}

void Tone3000::fetchImage (const String& url, std::function<void (Image)> done)
{
    auto live = alive;
    run ([url, live, done]
    {
        Image img;
        if (url.startsWith ("http"))
        {
            MemoryBlock data;
            if (URL (url).readEntireBinaryStream (data) && data.getSize() > 0)
                img = ImageFileFormat::loadFrom (data.getData(), data.getSize());
            if (img.isValid())
                img = img.rescaled (128, (int) (128.0 * img.getHeight() / jmax (1, img.getWidth())), Graphics::mediumResamplingQuality);
        }
        MessageManager::callAsync ([live, done, img] { if (*live && done) done (img); });
    });
}

void Tone3000::download (const Model& model, const File& file, std::function<void (bool, const String&)> done)
{
    auto live = alive;
    run ([this, live, model, file, done]
    {
        const auto r = authed ("GET", model.url, {}, &file);
        const bool ok = r.status >= 200 && r.status < 300 && r.error.isEmpty() && file.existsAsFile();
        const auto error = ok ? String() : describeError (r);
        MessageManager::callAsync ([live, done, ok, error] { if (*live && done) done (ok, error); });
    });
}
