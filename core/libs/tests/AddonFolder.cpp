#include "prx/libSceNpEntitlementAccess/AddonFolder.hpp"
#include <cstdio>

int main() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / "aps5-addon-folder-test";
    fs::remove_all(root);
    const auto add = [&](const char* name, const char* text) {
        fs::create_directories(root / name / "sce_sys");
        std::ofstream(root / name / "sce_sys" / "param.json") << text;
    };
    if (!AddonLabelsInFolder(root, "PPSA28997").empty()) return 1;
    add("a", "{ \"contentId\": \"UP9000-PPSA28997_00-SONSOFSPARTADDE0\" }");
    add("copy of a", "{\"contentId\":\"UP9000-PPSA28997_00-SONSOFSPARTADDE0\"}");
    add("other game", "{\"contentId\":\"UP9000-PPSA00000_00-OTHERGAMEADDON00\"}");
    add("broken", "{");
    const auto labels = AddonLabelsInFolder(root, "PPSA28997");
    fs::remove_all(root);
    if (labels != std::vector<std::string>{"SONSOFSPARTADDE0"}) return 2;
    std::puts("add-on folder: own add-on found once, others ignored");
}
