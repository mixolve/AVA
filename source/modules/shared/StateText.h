#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <cstring>
#include <string_view>
#include <vector>

// Writes a state exactly as JUCE does, only faster. A state is mostly the
// states inside it: megabytes of ready text that JUCE encodes bit by bit and
// writes letter by letter each time. Here they are put into place in blocks.
namespace ava::state_text
{
// The same text as juce::MemoryBlock::toBase64Encoding().
inline juce::String toBase64(const juce::MemoryBlock& data)
{
    static constexpr char letters[] = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+";
    const auto size = data.getSize();
    auto text = juce::String(juce::uint64(size));
    const auto headLength = text.getNumBytesAsUTF8();
    const auto count = (size * 8 + 5) / 6;
    text.preallocateBytes(headLength + 1 + count);

    auto* out = text.getCharPointer().getAddress() + headLength;
    *out++ = '.';
    const auto* in = static_cast<const juce::uint8*>(data.getData());
    size_t i = 0;
    for (; i + 3 <= size; i += 3)
    {
        const auto bits = juce::uint32(in[i]) | juce::uint32(in[i + 1]) << 8 | juce::uint32(in[i + 2]) << 16;
        *out++ = letters[bits & 63];
        *out++ = letters[(bits >> 6) & 63];
        *out++ = letters[(bits >> 12) & 63];
        *out++ = letters[bits >> 18];
    }
    if (i < size)
    {
        const auto bits = juce::uint32(in[i]) | (i + 1 < size ? juce::uint32(in[i + 1]) << 8 : 0u);
        *out++ = letters[bits & 63];
        *out++ = letters[(bits >> 6) & 63];
        if (i + 1 < size) *out++ = letters[(bits >> 12) & 63];
    }
    *out = 0;
    return text;
}

struct LongValue { juce::String mark, text; };

// 0: written as it is, 1: escaped, 2: left to JUCE (not ASCII).
inline const std::array<juce::uint8, 256>& letterKinds()
{
    static const auto kinds = []
    {
        std::array<juce::uint8, 256> result;
        for (size_t c = 0; c < result.size(); ++c) result[c] = c < 128 ? 1 : 2;
        for (const auto* c = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
                             " .,;:-()_+=?!$#@[]/|*%~{}'\\"; *c != 0; ++c)
            result[size_t(juce::uint8(*c))] = 0;
        return result;
    }();
    return kinds;
}

// Replaces the long values by short marks, in the order they are written.
inline void takeLongValues(juce::XmlElement& element, std::vector<LongValue>& taken)
{
    constexpr size_t longLength = 1024;
    const auto& kinds = letterKinds();
    for (int i = 0; i < element.getNumAttributes(); ++i)
    {
        const auto text = element.getAttributeValue(i);
        const auto* raw = text.toRawUTF8();
        const auto length = std::strlen(raw);
        if (length < longLength) continue;
        juce::uint8 seen = 0;
        for (size_t c = 0; c < length; ++c) seen |= kinds[size_t(juce::uint8(raw[c]))];
        if ((seen & 2) != 0) continue;
        const auto mark = "AVA0LONG0VALUE0" + juce::String(taken.size()).paddedLeft('0', 8) + "0END";
        const auto name = element.getAttributeName(i);
        element.setAttribute(name, mark);
        taken.push_back({ mark, text });
    }
    for (auto* child : element.getChildIterator()) takeLongValues(*child, taken);
}

// Puts the long values back; false if a mark is not where it was written.
inline bool putLongValues(const std::string_view frame, const std::vector<LongValue>& taken,
                          juce::MemoryOutputStream& out)
{
    const auto& kinds = letterKinds();
    size_t position = 0;
    for (const auto& value : taken)
    {
        const auto mark = value.mark.toStdString();
        const auto found = frame.find(mark, position);
        if (found == std::string_view::npos) return false;
        out.write(frame.data() + position, found - position);
        position = found + mark.size();

        const auto* raw = value.text.toRawUTF8();
        const auto* const end = raw + std::strlen(raw);
        while (raw != end)
        {
            const auto* stop = raw;
            while (stop != end && kinds[size_t(juce::uint8(*stop))] == 0) ++stop;
            out.write(raw, size_t(stop - raw));
            raw = stop;
            if (raw == end) break;
            switch (*raw)
            {
                case '&': out << "&amp;"; break;
                case '"': out << "&quot;"; break;
                case '>': out << "&gt;"; break;
                case '<': out << "&lt;"; break;
                default:  out << "&#" << int(*raw) << ';'; break;
            }
            ++raw;
        }
    }
    out.write(frame.data() + position, frame.size() - position);
    return true;
}

inline size_t expectedSize(const size_t frame, const std::vector<LongValue>& taken)
{
    auto size = frame + 256;
    for (const auto& value : taken) size += value.text.getNumBytesAsUTF8() + 256;
    return size;
}

// The same bytes as juce::AudioProcessor::copyXmlToBinary().
inline void copyXmlToBinary(const juce::XmlElement& xml, juce::MemoryBlock& destination)
{
    juce::XmlElement light(xml);
    std::vector<LongValue> taken;
    takeLongValues(light, taken);
    if (!taken.empty())
    {
        juce::MemoryBlock frame;
        juce::AudioProcessor::copyXmlToBinary(light, frame);
        juce::MemoryOutputStream out(expectedSize(frame.getSize(), taken));
        if (putLongValues({ static_cast<const char*>(frame.getData()), frame.getSize() }, taken, out))
        {
            destination.replaceAll(out.getData(), out.getDataSize());
            // The header holds the length of the text, without itself and the final zero.
            const auto length = juce::ByteOrder::swapIfBigEndian(juce::uint32(destination.getSize() - 9));
            std::memcpy(static_cast<char*>(destination.getData()) + 4, &length, sizeof(length));
            return;
        }
    }
    juce::AudioProcessor::copyXmlToBinary(xml, destination);
}

// The same text as juce::XmlElement::toString().
inline juce::String toString(const juce::XmlElement& xml)
{
    juce::XmlElement light(xml);
    std::vector<LongValue> taken;
    takeLongValues(light, taken);
    if (taken.empty()) return xml.toString();
    const auto frame = light.toString();
    juce::MemoryOutputStream out(expectedSize(frame.getNumBytesAsUTF8(), taken));
    if (!putLongValues({ frame.toRawUTF8(), frame.getNumBytesAsUTF8() }, taken, out)) return xml.toString();
    juce::String text;
    text.preallocateBytes(out.getDataSize());
    auto* raw = text.getCharPointer().getAddress();
    std::memcpy(raw, out.getData(), out.getDataSize());
    raw[out.getDataSize()] = 0;
    return text;
}
}
