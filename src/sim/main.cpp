#include "world/boundary/ini_io.hpp"
#include "world/core/bend_config.hpp"
#include "world/core/surface_model.hpp"

#include <cassert>
#include <sstream>

int main()
{
    using namespace world::units;
    using namespace world::bend;
    using namespace world::surface;
    using namespace world::boundary;

    BendConfig authored{};
    authored.radius.set(260.0 * metre); // Only pinned field written to sparse .ini
    SurfacePreset surf = make_dense_asphalt_preset();

    const std::vector<IniField> out_fields{
        bind_setting(authored.radius),
        bind_setting(authored.half_lane_width),
        bind_setting(surf.void_storage_depth)};
    std::ostringstream saved{};
    write_sparse_ini(saved, "ral_ekl3_default", out_fields);
    assert(saved.str().find("half_lane_width") == std::string::npos);

    BendConfig                  fresh_bend{};
    SurfacePreset               fresh_surf = make_dense_asphalt_preset();
    const std::vector<IniField> in_fields{
        bind_setting(fresh_bend.radius),
        bind_setting(fresh_bend.half_lane_width),
        bind_setting(fresh_surf.void_storage_depth)};
    std::istringstream  input(saved.str());
    const IniLoadReport report = read_sparse_ini(input, in_fields);

    assert(report.base_preset == "ral_ekl3_default");
    assert(report.unknown_keys.empty());
    assert(fresh_bend.radius.pinned && fresh_bend.radius() == Length{260.0 * metre});
    assert(!fresh_bend.half_lane_width.pinned);
    return 0;
}
