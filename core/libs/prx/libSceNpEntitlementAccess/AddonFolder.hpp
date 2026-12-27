#ifndef CORE_LIBS_PRX_LIBSCENPENTITLEMENTACCESS_ADDONFOLDER_HPP
#define CORE_LIBS_PRX_LIBSCENPENTITLEMENTACCESS_ADDONFOLDER_HPP

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

// Labels of the unpacked add-ons below `folder` that belong to `titleId`. An add-on is recognised by the
// contentId in its sce_sys/param.json: <publisher>-<title id>_00-<16 character label>.
inline std::vector<std::string> AddonLabelsInFolder(const std::filesystem::path& folder, const std::string& titleId) {
    std::vector<std::string> labels;
    std::error_code error;
    if (!std::filesystem::is_directory(folder, error)) return labels;
    static const std::regex contentId("\"contentId\"\\s*:\\s*\"[A-Z0-9]{6}-([A-Z0-9]{9})_\\d\\d-([A-Z0-9]{16})\"");
    for (std::filesystem::recursive_directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error)) {
        if (it->path().filename() != "param.json") continue;
        std::ifstream file(it->path(), std::ios::binary);
        const std::string text(std::istreambuf_iterator<char>(file), {});
        std::smatch match;
        if (std::regex_search(text, match, contentId) && match[1] == titleId && std::find(labels.begin(), labels.end(), match[2]) == labels.end()) labels.push_back(match[2]);
    }
    std::sort(labels.begin(), labels.end());
    return labels;
}

#endif
