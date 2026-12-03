#pragma once
#include "Common.h"

/** TONE3000 (tone3000.com) client: sign in with a device code, search tones, list a tone's models, download a model.

    Sign-in (RFC 8628 device flow): the app shows a short code, the user enters it at tone3000.com/activate, the app
    polls for the tokens. Tokens are kept in the app settings and refreshed when they expire. Only the publishable
    client id is in the app (no secret key).

    All network calls run on a background thread; the callbacks come back on the message thread. */
class Tone3000 final
{
public:
    static Tone3000& get();
    /** Before JUCE shuts down. */
    static void shutdown();

    static constexpr const char* clientId = "t3k_pub_awELYcXiHiewZ5ZEbHa6ju8JbWrcd_3X";
    static constexpr const char* catalogUrl = "https://www.tone3000.com";

    struct Tone
    {
        String id, title, gear, format, creator, license, url, imageUrl;
        int models = 0, downloads = 0;
        bool favourite = false;
    };

    struct Model
    {
        String id, name, url, size;
        int architecture = 0;    // NAM A1 / A2 (0 for IRs)
        int64 bytes = 0;
    };

    struct Query
    {
        String text;
        String format = "nam";   // "nam" or "ir"
        String gear;             // "" (all), "amp", "amp-cab", "pedal", "outboard", "cab" ...
        String architecture = "2";
        int page = 1;
        bool favourites = false; // your favourites on TONE3000 instead of a search
    };

    // Sign-in
    bool isSignedIn() const;
    String getUserName() const;
    /** onCode (user code, address to open) comes first, onDone (ok, error) when the user approved or it failed. */
    void startSignIn (std::function<void (const String& userCode, const String& verifyUrl)> onCode,
                      std::function<void (bool ok, const String& error)> onDone);
    void cancelSignIn();
    void signOut();

    // Catalogue
    void search (const Query&, std::function<void (std::vector<Tone>, int totalPages, const String& error)>);
    void listModels (const String& toneId, const String& architecture, std::function<void (std::vector<Model>, const String& error)>);
    /** A tone's picture (small, cached in memory). The callback gets an invalid image when there is none. */
    void fetchImage (const String& url, std::function<void (Image)>);
    /** Downloads into 'file' (overwritten). */
    void download (const Model&, const File& file, std::function<void (bool ok, const String& error)>);

    /** Tests point this at a fake server. Default https://www.tone3000.com/api/v1. */
    static String apiBase();

    struct Response
    {
        int status = 0;
        String body, error;
    };

    ~Tone3000();

private:
    Tone3000();

    void run (std::function<void()> job);
    Response request (const String& method, const String& pathOrUrl, const StringPairArray& form, bool withAuth, const File* saveTo = nullptr);
    Response authed (const String& method, const String& pathOrUrl, const StringPairArray& form, const File* saveTo = nullptr);
    bool refreshTokens();
    void storeTokens (const var& json);
    static String describeError (const Response&);

    ThreadPool pool { ThreadPoolOptions{}.withThreadName ("TONE3000").withNumberOfThreads (2) };   // sign-in polling + requests
    CriticalSection tokenLock;
    String accessToken, refreshToken, userName;
    int64 expiresAtMs = 0;
    std::atomic<bool> signInCancelled { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};
