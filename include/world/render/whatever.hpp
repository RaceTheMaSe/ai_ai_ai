// Packs a camera-relative float32 vertex offset at the GPU upload boundary.
[[nodiscard]] constexpr std::array<float, 3> camera_relative_f32(
    const Position<LocalTangentFrame>& world_pt,
    const Position<LocalTangentFrame>& cam_pos
) noexcept {
    const Displacement<LocalTangentFrame> rel = world_pt - cam_pos;
    return {
        static_cast<float>(rel.x.numerical_value_in(metre)),
        static_cast<float>(rel.y.numerical_value_in(metre)),
        static_cast<float>(rel.z.numerical_value_in(metre))
    };
}
