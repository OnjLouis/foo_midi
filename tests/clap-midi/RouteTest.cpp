#include "../../Infrastructure/PluginRoute.h"
#include <array>

int main()
{
    using namespace PluginRoute;
    if (Resolve(-1, false, true) != Plugin || Resolve(-1, true, true) != Plugin ||
        Resolve(-1, true, false) != BuiltIn || Resolve(-1, false, false) != Default) return 1;
    for (auto route : {Default, BuiltIn, Plugin})
        if (Resolve(route, false, true) != route || Resolve(route, true, false) != route) return 2;

    struct Model { const char* id; };
    std::array<Model, 3> models {{{"mt32"}, {"sc55"}, {"cm64"}}};
    const auto get = [&](unsigned i) { return &models[i]; };
    if (FindModel("sc55", 3, get) != 1 || FindModel("mt32", 3, get) != 0) return 3;
    std::swap(models[1], models[2]);
    if (FindModel("sc55", 3, get) != 2 || FindModel("sc55", 2, get) != Missing) return 4;
    if (FindModel("", 3, get) != 0 || FindModel("", 0, get) != Missing) return 5;
}
