#pragma once
#include "Common.h"

namespace ParamText
{
    /** Value as text with its unit ("-6.2 dB"), for a normalised (0..1) value. */
    inline String format (AudioProcessorParameter& p, float normalised)
    {
        auto text = p.getText (normalised, 32);
        const auto unit = p.getLabel();

        if (unit.isNotEmpty() && ! text.endsWithIgnoreCase (unit))
            text << " " << unit;

        return text;
    }
}
