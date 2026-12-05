#include "ProjectOperations.hpp"

#include <stdexcept>
#include "ProjectSession.hpp"

namespace app
{
void openProject(ProjectSession& session, const std::filesystem::path& path, const bool discardUnsaved,
    const bool requireAbsolute)
{
    if (requireAbsolute && !path.is_absolute())
        throw std::runtime_error("Project path must be absolute");
    if (session.isDirty() && !discardUnsaved)
        throw std::runtime_error("Project has unsaved changes; set discard_unsaved to true to open another project");
    session.open(path);
}

void saveProject(ProjectSession& session, const std::filesystem::path& path, const bool requireAbsolute)
{
    const auto& target = path.empty() ? session.getPath() : path;
    if (target.empty())
        throw std::runtime_error("Project has no path; provide an absolute save path");
    if (requireAbsolute && !path.empty() && !target.is_absolute())
        throw std::runtime_error("Project path must be absolute");
    session.save(target);
}
} // namespace app
