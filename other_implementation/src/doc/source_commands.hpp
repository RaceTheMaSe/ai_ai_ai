#pragma once
#include <doc/history.hpp>
#include <doc/snapshot.hpp>
#include <doc/source.hpp>
#include <optional>
#include <units/quantity.hpp>
#include <utility>
#include <vector>

namespace doc
{

// Reversible command replacing (or creating / erasing) the complete horizontal source
// and upstream provenance of one alignment corridor.
//
// Typical workflows covered by this single command:
// - Promoting an imported OSM edge into a new ElementChain corridor:
//     beforeSource = std::nullopt, afterSource = ElementChain{...}
//     (Undo erases the corridor; Redo restores it with the exact same CorridorId.)
// - Promoting a corner-based PiChain (PI / German: "Winkelpunkt-Achse") one-way into
//   a sequential ElementChain (OpenDRIVE <planView> / German: "Elementfolge"):
//     beforeSource = PiChain{...}, afterSource = ElementChain{...}
//     (Undo restores the original PI vertices and IDs verbatim.)
// - Appending, splitting, or merging elements inside an ElementChain corridor:
//     beforeSource = old ElementChain, afterSource = updated ElementChain
class SetCorridorSourceCommand final : public Command
{
public:
    SetCorridorSourceCommand(
        CorridorId                    corridorId,
        std::optional<CorridorSource> beforeSource,
        std::optional<ExternalRef>    beforeRef,
        std::optional<CorridorSource> afterSource,
        std::optional<ExternalRef>    afterRef) : corridorId_(corridorId),
                                               beforeSource_(std::move(beforeSource)),
                                               beforeRef_(std::move(beforeRef)),
                                               afterSource_(std::move(afterSource)),
                                               afterRef_(std::move(afterRef)) {}

    void apply(Document& doc, std::vector<DirtySpan>& dirtyOut) override
    {
        restore(doc, afterSource_, afterRef_, dirtyOut);
    }

    void revert(Document& doc, std::vector<DirtySpan>& dirtyOut) override
    {
        restore(doc, beforeSource_, beforeRef_, dirtyOut);
    }

private:
    static void appendCompiledSpan(
        CorridorId              id,
        const Document&         doc,
        std::vector<DirtySpan>& dirtyOut)
    {
        const auto compiled = doc.compiledFor(id);
        if (!compiled || compiled->elements.empty())
        {
            return;
        }
        const curve2d::Element& first = compiled->elements.front();
        const curve2d::Element& last  = compiled->elements.back();
        dirtyOut.push_back(DirtySpan{
            id,
            first.start,
            last.start + last.length});
    }

    void restore(
        Document&                            doc,
        const std::optional<CorridorSource>& source,
        const std::optional<ExternalRef>&    externalRef,
        std::vector<DirtySpan>&              dirtyOut) const
    {
        appendCompiledSpan(corridorId_, doc, dirtyOut);
        if (source.has_value())
        {
            doc.setSource(corridorId_, *source, externalRef);
            appendCompiledSpan(corridorId_, doc, dirtyOut);
        }
        else
        {
            doc.eraseCorridor(corridorId_);
        }
    }

    CorridorId                    corridorId_ = 0;
    std::optional<CorridorSource> beforeSource_;
    std::optional<ExternalRef>    beforeRef_;
    std::optional<CorridorSource> afterSource_;
    std::optional<ExternalRef>    afterRef_;
};

// Reversible command attaching, replacing, or removing an optional
// crosssection::CrossSectionSpec ("Regelquerschnitt" / OpenDRIVE <lanes>)
// on one alignment corridor.
class SetCrossSectionCommand final : public Command
{
public:
    SetCrossSectionCommand(
        CorridorId                                    corridorId,
        std::optional<crosssection::CrossSectionSpec> before,
        std::optional<crosssection::CrossSectionSpec> after) : corridorId_(corridorId),
                                                               before_(std::move(before)),
                                                               after_(std::move(after)) {}

    void apply(Document& doc, std::vector<DirtySpan>& dirtyOut) override
    {
        restore(doc, after_, dirtyOut);
    }

    void revert(Document& doc, std::vector<DirtySpan>& dirtyOut) override
    {
        restore(doc, before_, dirtyOut);
    }

private:
    void restore(
        Document&                                            doc,
        const std::optional<crosssection::CrossSectionSpec>& spec,
        std::vector<DirtySpan>&                              dirtyOut) const
    {
        doc.setCrossSection(corridorId_, spec);
        const auto compiled = doc.compiledFor(corridorId_);
        if (!compiled || compiled->elements.empty())
        {
            return;
        }
        const curve2d::Element& first = compiled->elements.front();
        const curve2d::Element& last  = compiled->elements.back();
        dirtyOut.push_back(DirtySpan{
            corridorId_,
            first.start,
            last.start + last.length});
    }

    CorridorId                                    corridorId_ = 0;
    std::optional<crosssection::CrossSectionSpec> before_;
    std::optional<crosssection::CrossSectionSpec> after_;
};

// Reversible command attaching, replacing, or removing an optional
// vprofile::ProfileSpec ("Höhenplan" / OpenDRIVE <elevationProfile>)
// on one alignment corridor.
class SetVerticalProfileCommand final : public Command
{
public:
    SetVerticalProfileCommand(
        CorridorId                           corridorId,
        std::optional<vprofile::ProfileSpec> before,
        std::optional<vprofile::ProfileSpec> after) : corridorId_(corridorId),
                                                      before_(std::move(before)),
                                                      after_(std::move(after)) {}

    void apply(Document& doc, std::vector<DirtySpan>& dirtyOut) override
    {
        restore(doc, after_, dirtyOut);
    }

    void revert(Document& doc, std::vector<DirtySpan>& dirtyOut) override
    {
        restore(doc, before_, dirtyOut);
    }

private:
    void restore(
        Document&                                   doc,
        const std::optional<vprofile::ProfileSpec>& spec,
        std::vector<DirtySpan>&                     dirtyOut) const
    {
        doc.setVerticalProfile(corridorId_, spec);
        const auto compiled = doc.compiledFor(corridorId_);
        if (!compiled || compiled->elements.empty())
        {
            return;
        }
        const curve2d::Element& first = compiled->elements.front();
        const curve2d::Element& last  = compiled->elements.back();
        dirtyOut.push_back(DirtySpan{
            corridorId_,
            first.start,
            last.start + last.length});
    }

    CorridorId                           corridorId_ = 0;
    std::optional<vprofile::ProfileSpec> before_;
    std::optional<vprofile::ProfileSpec> after_;
};

// Reversible command updating surface material patches ("Deckschicht" /
// OpenDRIVE <material>) on one corridor independently of CrossSectionSpec.
class SetMaterialPatchesCommand final : public Command
{
public:
    SetMaterialPatchesCommand(
        CorridorId                              corridorId,
        std::vector<crosssection::SurfacePatch> before,
        std::vector<crosssection::SurfacePatch> after,
        DirtySpan                               dirtySpan) : corridorId_(corridorId),
                               before_(std::move(before)),
                               after_(std::move(after)),
                               dirtySpan_(dirtySpan) {}

    void apply(Document& doc, std::vector<DirtySpan>& dirtyOut) override
    {
        doc.setMaterialPatches(corridorId_, after_);
        dirtyOut.push_back(dirtySpan_);
    }

    void revert(Document& doc, std::vector<DirtySpan>& dirtyOut) override
    {
        doc.setMaterialPatches(corridorId_, before_);
        dirtyOut.push_back(dirtySpan_);
    }

private:
    CorridorId                              corridorId_ = 0;
    std::vector<crosssection::SurfacePatch> before_;
    std::vector<crosssection::SurfacePatch> after_;
    DirtySpan                               dirtySpan_{};
};

} // namespace doc
