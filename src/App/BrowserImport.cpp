#include <iostream>
#include <stdexcept>
#include <utility>
#include <vector>

#include "Project/ShadertoyImport.hpp"

#include "BrowserImport.hpp"


namespace Ftoy::App
{
BrowserImport::BrowserImport(ProjectSession& session) : session(session)
{
}

bool BrowserImport::prepare(const std::string_view json, std::vector<std::string>& warnings)
{
    auto catalog = std::vector<Project::ShadertoyAsset> {};
    for (const auto& asset : session.getCatalog())
    {
        const auto kind = asset.kind == Render::StaticMediaKind::Cubemap ? Project::ChannelSource::Cubemap :
            asset.kind == Render::StaticMediaKind::Volume ? Project::ChannelSource::Volume :
            Project::ChannelSource::Texture2D;
        catalog.emplace_back(Project::ShadertoyAsset { asset.path.stem().string(), kind });
    }
    auto converted = Project::importShadertoy(json, catalog);
    warnings = std::move(converted.warnings);
    if (converted.project.metadata.createdDate.empty())
        warnings.emplace_back("info.date: creation date is missing or invalid in the incoming project");
    if (!session.getPath().empty() && session.isDirty())
        session.save(session.getPath());
    candidate = std::move(converted.project);
    return session.getPath().empty();
}

BrowserImportResult BrowserImport::finish(
    const BrowserImportChoice choice, const std::function<BrowserImportResult()>& saveAs)
{
    if (!candidate)
        throw std::logic_error("No incoming project");
    if (choice == BrowserImportChoice::Cancel)
    {
        cancel();
        return BrowserImportResult::Cancelled;
    }
    if (choice == BrowserImportChoice::Save)
    {
        const auto result = saveAs();
        if (result != BrowserImportResult::Success)
        {
            cancel();
            return result;
        }
    }
    session.replaceImported(std::move(*candidate));
    cancel();
    return BrowserImportResult::Success;
}

bool BrowserImport::isPending() const
{
    return candidate.has_value();
}

void BrowserImport::cancel()
{
    candidate.reset();
}
std::optional<bool> handleBrowserImportRequest(BrowserImport& importer, BrowserBridge::Server& server,
    const BrowserBridge::Request& request, const std::function<void()>& resetForProject)
{
    if (request.method != "export_project")
    {
        server.respond(request.token, "error", "Operation is not supported");
        return std::nullopt;
    }
    try
    {
        auto warnings = std::vector<std::string> {};
        const auto needsChoice = importer.prepare(request.project, warnings);
        for (const auto& warning : warnings)
            std::cerr << "Browser Bridge: " << warning << '\n';
        if (needsChoice)
        {
            server.respond(request.token, "awaiting_user");
            return true;
        }
        importer.finish(BrowserImportChoice::Discard, {});
        resetForProject();
        server.respond(request.token, "success");
        return false;
    }
    catch (const std::exception&)
    {
        importer.cancel();
        std::cerr << "Browser Bridge: project import or save failed\n";
        server.respond(request.token, "error", "Cannot import project or save current project");
        return std::nullopt;
    }
}

}
