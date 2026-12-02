#include "Modules/ParamBinding.h"

String ParamBinding::normalise (const String& s)
{
    String out;
    for (auto c : s)
        if (CharacterFunctions::isLetterOrDigit (c))
            out << CharacterFunctions::toLowerCase (c);
    return out;
}

ParamBinding::ParamBinding (AudioPluginInstance& instance)
{
    for (auto* p : instance.getParameters())
    {
        if (auto* hosted = dynamic_cast<HostedAudioProcessorParameter*> (p))
        {
            const auto id = hosted->getParameterID().trim();
            if (id.containsOnly ("0123456789") && id.isNotEmpty())
                byId[(uint32) id.getLargeIntValue()] = p;
        }

        const auto key = normalise (p->getName (256));
        if (key.isNotEmpty() && byName.find (key) == byName.end())
            byName[key] = p;
    }
}

AudioProcessorParameter* ParamBinding::find (const String& attribute) const
{
    const auto hash = (uint32) attribute.hashCode();

    for (auto id : { hash & 0x7fffffffu, hash })
        if (auto it = byId.find (id); it != byId.end())
            return it->second;

    if (auto it = byName.find (normalise (attribute)); it != byName.end())
        return it->second;

    return nullptr;
}

ParamBinding::Stats ParamBinding::statsFor (const StringArray& attributes) const
{
    Stats s;

    for (auto& a : attributes)
    {
        const auto hash = (uint32) a.hashCode();

        if (byId.count (hash & 0x7fffffffu) > 0 || byId.count (hash) > 0)
            ++s.byId;
        else if (byName.count (normalise (a)) > 0)
            ++s.byName;
        else
            ++s.unbound;
    }

    return s;
}
