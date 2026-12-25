// Geometry shared by traversal, the district renderer and the interaction HUD.
struct RoofLadder {
    detail::Bounds deck, obstacle;
    Vec wall;
    float deckHeight;
    float yaw;
    int rungs() const { return std::max(1,int((deckHeight-bodyHeight(bottom()))/.32f+.5f)); }
    Vec bottom() const { return {wall.x, wall.z + .82f}; }
    Vec lookout() const { return {deck.x1 - 1.35f, deck.z0 + 1.55f}; }
    Vec supply() const { return {wall.x-.94f, deck.z1-4.1f}; }
    Vec grip() const { return {wall.x, wall.z + .31f}; }
    Vec top() const { return {wall.x, deck.z1 - .66f}; }
};
inline constexpr RoofLadder roofLadders[] = {
    // Block 00 shell and its roof vent.
    {{-72.f, 39.f, -63.f, 46.f}, {-70.7f, 40.3f, -69.f, 41.8f},
     {-67.5f, 46.f}, 4.20f, detail::pi},
    // Foundry 1, including the .18 m slab overhang and .22 m coping.
    {{-47.18f, -112.18f, -24.82f, -88.82f}, {},
     {-36.f, -89.f}, 5.88f + .22f + 3.f + 1.5f * .17f, detail::pi},
};
