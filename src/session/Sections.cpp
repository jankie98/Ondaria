/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Sections.h"

#include "Arrangement.h"
#include "Automation.h"
#include "Freeze.h"
#include "Groups.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace sonora::sections
{

namespace
{
    const juce::Identifier listTree ("ONDARIASEZIONI"), sectionTree ("SEZIONE");
    const juce::Identifier idProperty ("id"), startProperty ("start"), lengthProperty ("length"), nameProperty ("name"), colourProperty ("colour");

    constexpr double epsilon = 1.0e-4;

    te::BeatPosition farAway()      { return te::BeatPosition::fromBeats (1.0e7); }

    juce::UndoManager* undo (te::Edit& e)       { return &e.getUndoManager(); }
    juce::ValueTree list (te::Edit& e)          { return e.state.getChildWithName (listTree); }
    juce::ValueTree find (te::Edit& e, int id)  { return list (e).getChildWithProperty (idProperty, id); }

    Section read (const juce::ValueTree& v)
    {
        return { v[idProperty], te::BeatPosition::fromBeats ((double) v[startProperty]), te::BeatDuration::fromBeats ((double) v[lengthProperty]),
                 v[nameProperty].toString(), juce::Colour::fromString (v[colourProperty].toString()) };
    }

    void write (te::Edit& e, juce::ValueTree v, te::BeatPosition start, te::BeatDuration length)
    {
        v.setProperty (startProperty, start.inBeats(), undo (e));
        v.setProperty (lengthProperty, length.inBeats(), undo (e));
    }

    int nextId (te::Edit& e)
    {
        int id = 1;

        for (auto v : list (e))
            id = juce::jmax (id, (int) v[idProperty] + 1);

        return id;
    }

    /** Il colore di un nome comune ("Strofa 2" e' una strofa), trasparente per gli altri. */
    juce::Colour colourFor (const juce::String& name)
    {
        for (auto& [common, colour] : getCommonNames())
            if (name.startsWithIgnoreCase (common))
                return colour;

        return {};
    }

    /** Un brano comincia quasi sempre cosi'; poi si va per numero. */
    juce::String nameForNew (te::Edit& e, te::BeatPosition start)
    {
        const auto existing = getSections (e);

        if (existing.empty())
            return start == te::BeatPosition() ? "Intro" : "Strofa";

        const Section* before = nullptr;

        for (auto& s : existing)
            if (s.start < start)
                before = &s;

        if (before != nullptr)
        {
            if (before->name.startsWithIgnoreCase ("Intro") || before->name.startsWithIgnoreCase ("Ponte"))
                return before->name.startsWithIgnoreCase ("Ponte") ? "Ritornello" : "Strofa";

            if (before->name.startsWithIgnoreCase ("Strofa"))
                return "Ritornello";

            if (before->name.startsWithIgnoreCase ("Ritornello"))
                return "Strofa";
        }

        return "Sezione " + juce::String (existing.size() + 1);
    }

    //==============================================================================
    /** Un tratto di brano e dove va a finire. Lo stesso tratto puo' comparire due volte. */
    struct Block
    {
        te::BeatPosition from, to, dest;

        te::BeatDuration shift() const                      { return dest - from; }
        bool contains (te::BeatPosition p) const            { return p >= from - te::BeatDuration::fromBeats (epsilon) && p < to - te::BeatDuration::fromBeats (epsilon); }
    };

    juce::Result checkTracks (te::Edit& e)
    {
        for (auto t : te::getAudioTracks (e))
            if (freeze::isFrozen (*t))
                return juce::Result::fail ("Scongela prima \"" + t->getName() + "\": le sue clip devono potersi spostare");

        return e.getTransport().isRecording() ? juce::Result::fail ("Ferma prima la registrazione") : juce::Result::ok();
    }

    void rearrangeAutomation (te::AutomatableParameter& p, const std::vector<Block>& blocks)
    {
        if (! automation::hasAutomation (p))
            return;

        auto& curve = p.getCurve();
        auto& ts = p.getEdit().tempoSequence;

        struct Point { double beat; float value, curve; };
        std::vector<Point> before, after;

        for (int i = 0; i < curve.getNumPoints(); ++i)
            before.push_back ({ ts.toBeats (curve.getPointTime (i)).inBeats(), curve.getPointValue (i), curve.getPointCurve (i) });

        const auto valueAt = [&] (double beat) { return curve.getValueAt (ts.toTime (te::BeatPosition::fromBeats (beat)), p.getCurrentBaseValue()); };

        for (auto& b : blocks)
        {
            const double from = b.from.inBeats(), to = b.to.inBeats(), shift = b.shift().inBeats();
            const bool open = b.to == farAway();

            // Ai bordi un punto in piu': il tratto suona come prima anche accanto a vicini nuovi
            if (std::none_of (before.begin(), before.end(), [from] (auto& x) { return std::abs (x.beat - from) < epsilon; }))
                after.push_back ({ from + shift, valueAt (from), 0.0f });

            for (auto& x : before)
                if (x.beat >= from - epsilon && x.beat < to - epsilon)
                    after.push_back ({ x.beat + shift, x.value, x.curve });

            if (! open)
                after.push_back ({ to + shift - epsilon, valueAt (to - epsilon), 0.0f });
        }

        std::stable_sort (after.begin(), after.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });
        curve.clear (undo (p.getEdit()));

        for (auto& x : after)
            curve.addPoint (ts.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, x.beat))), x.value, x.curve, undo (p.getEdit()));
    }

    /** Il brano rimontato a pezzi. I blocchi coprono tutta la linea del tempo. */
    void rearrange (te::Edit& e, const std::vector<Block>& blocks)
    {
        for (auto t : te::getAudioTracks (e))
        {
            for (auto& b : blocks)
                arrangement::splitClips (arrangement::getClips (*t), b.from);

            // Prima si decide tutto, poi si sposta: spostandosi le clip finiscono sotto altri blocchi
            std::vector<std::pair<te::Clip*, te::BeatPosition>> moves;

            for (auto c : arrangement::getClips (*t))
            {
                bool placed = false;
                const auto start = c->getStartBeat();

                for (auto& b : blocks)
                    if (b.contains (start))
                        if (auto clip = std::exchange (placed, true) ? arrangement::copyInPlace (*c) : c)
                            moves.push_back ({ clip, start + b.shift() });
            }

            for (auto& [c, start] : moves)
                if (std::abs ((c->getStartBeat() - start).inBeats()) > epsilon)
                    arrangement::moveClip (*c, start);

            for (auto& info : automation::getParameters (*t))
                rearrangeAutomation (*info.param, blocks);
        }

        for (auto g : groups::getGroups (e))
            for (auto& info : automation::getParameters (*g))
                rearrangeAutomation (*info.param, blocks);

        // Le etichette seguono; una sezione tagliata a meta' non capita, si sposta solo ai bordi
        std::vector<std::pair<juce::ValueTree, te::BeatPosition>> labels;
        std::vector<juce::ValueTree> copies;

        for (auto v : list (e))
        {
            bool placed = false;
            const auto start = read (v).start;

            for (auto& b : blocks)
                if (b.contains (start))
                {
                    auto label = v;

                    if (std::exchange (placed, true))
                        copies.push_back (label = v.createCopy());

                    labels.push_back ({ label, start + b.shift() });
                }
        }

        for (auto& c : copies)
        {
            c.setProperty (idProperty, nextId (e), nullptr);
            list (e).appendChild (c, undo (e));
        }

        for (auto& [v, start] : labels)
            v.setProperty (startProperty, start.inBeats(), undo (e));
    }
}

//==============================================================================
std::vector<Section> getSections (te::Edit& e)
{
    std::vector<Section> all;

    for (auto v : list (e))
        all.push_back (read (v));

    std::sort (all.begin(), all.end(), [] (auto& a, auto& b) { return a.start < b.start; });
    return all;
}

std::optional<Section> getSectionAt (te::Edit& e, te::BeatPosition p)
{
    for (auto& s : getSections (e))
        if (p >= s.start && p < s.getEnd())
            return s;

    return {};
}

std::optional<Section> getSection (te::Edit& e, int id)
{
    auto v = find (e, id);
    return v.isValid() ? std::optional (read (v)) : std::nullopt;
}

const std::vector<std::pair<juce::String, juce::Colour>>& getCommonNames()
{
    static const std::vector<std::pair<juce::String, juce::Colour>> names
    {
        { "Intro", juce::Colour (0xff5b74b8) }, { "Strofa", juce::Colour (0xff3fb868) }, { "Pre-ritornello", juce::Colour (0xff2fa6a0) },
        { "Ritornello", juce::Colour (0xffc98a35) }, { "Ponte", juce::Colour (0xff8a63c4) }, { "Assolo", juce::Colour (0xffcf5b5b) }, { "Finale", juce::Colour (0xff7c838f) }
    };

    return names;
}

int add (te::Edit& e, te::BeatPosition start, te::BeatDuration length, const juce::String& wanted)
{
    start = juce::jmax (te::BeatPosition(), start);

    if (getSectionAt (e, start))
        return 0;

    for (auto& s : getSections (e))
        if (s.start > start)
            length = juce::jmin (length, s.start - start);

    if (length <= te::BeatDuration::fromBeats (epsilon))
        return 0;

    const auto name = wanted.isNotEmpty() ? wanted : nameForNew (e, start);
    auto colour = colourFor (name);

    if (colour.isTransparent())
        colour = getCommonNames()[getSections (e).size() % getCommonNames().size()].second;

    const int id = nextId (e);
    e.state.getOrCreateChildWithName (listTree, undo (e))
        .appendChild (juce::ValueTree (sectionTree, { { idProperty, id }, { startProperty, start.inBeats() }, { lengthProperty, length.inBeats() },
                                                      { nameProperty, name }, { colourProperty, colour.toString() } }), undo (e));
    return id;
}

void rename (te::Edit& e, int id, const juce::String& name)
{
    auto v = find (e, id);

    if (! v.isValid() || name.trim().isEmpty())
        return;

    v.setProperty (nameProperty, name.trim(), undo (e));

    if (const auto c = colourFor (name.trim()); ! c.isTransparent())
        setColour (e, id, c);
}

void setColour (te::Edit& e, int id, juce::Colour c)
{
    if (auto v = find (e, id); v.isValid())
        v.setProperty (colourProperty, c.toString(), undo (e));
}

void setRange (te::Edit& e, int id, te::BeatPosition start, te::BeatPosition end, te::BeatDuration minLength)
{
    auto v = find (e, id);

    if (! v.isValid())
        return;

    const auto now = read (v);
    te::BeatPosition low, high = farAway();

    for (auto& s : getSections (e))
    {
        if (s.id != id && s.start < now.start)      low = s.getEnd();
        if (s.id != id && s.start > now.start)      high = juce::jmin (high, s.start);
    }

    start = juce::jlimit (low, juce::jmax (low, now.getEnd() - minLength), start);
    end = juce::jlimit (juce::jmin (high, start + minLength), high, end);
    write (e, v, start, end - start);
}

void remove (te::Edit& e, int id)
{
    list (e).removeChild (find (e, id), undo (e));
}

te::BeatPosition getDropPosition (te::Edit& e, int id, te::BeatPosition p)
{
    const auto bar = juce::jmax (1.0, arrangement::barLength (e).inBeats());
    auto best = te::BeatPosition::fromBeats (juce::jmax (0.0, std::round (p.inBeats() / bar) * bar));

    // Dentro una sezione si va al bordo piu' vicino: a meta' la si spezzerebbe
    for (auto& s : getSections (e))
        if (best > s.start && best < s.getEnd())
            best = p - s.start < s.getEnd() - p ? s.start : s.getEnd();

    // Sui suoi stessi bordi resta dov'e'
    if (auto s = getSection (e, id); s && best >= s->start && best <= s->getEnd())
        best = s->start;

    return best;
}

juce::Result moveWithContent (te::Edit& e, int id, te::BeatPosition position)
{
    const auto s = getSection (e, id);

    if (! s || (position >= s->start && position <= s->getEnd()))
        return juce::Result::ok();

    if (auto r = checkTracks (e); r.failed())
        return r;

    const auto start = s->start, end = s->getEnd();

    if (position < start)
        rearrange (e, { { {}, position, {} }, { position, start, position + s->length }, { start, end, position }, { end, farAway(), end } });
    else
        rearrange (e, { { {}, start, {} }, { start, end, position - s->length }, { end, position, start }, { position, farAway(), position } });

    return juce::Result::ok();
}

juce::Result duplicateWithContent (te::Edit& e, int id)
{
    const auto s = getSection (e, id);

    if (! s)
        return juce::Result::ok();

    if (auto r = checkTracks (e); r.failed())
        return r;

    rearrange (e, { { {}, s->getEnd(), {} }, { s->start, s->getEnd(), s->getEnd() }, { s->getEnd(), farAway(), s->getEnd() + s->length } });
    return juce::Result::ok();
}

} // namespace sonora::sections
