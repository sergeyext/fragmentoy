#include <iostream>
#include <stdexcept>
#include <utility>
#include <vector>

// #include <fstream> // Enable with the temporary diagnostic capture below.

#include "Project/ShadertoyImport.hpp"

#include "BrowserImport.hpp"


namespace Ftoy::App
{
static std::vector<Project::ShadertoyAsset> shadertoyCatalog(const ProjectSession& session)
{
    auto catalog = std::vector<Project::ShadertoyAsset> {};
    for (const auto& asset : session.getCatalog())
    {
        const auto kind = asset.isVideo ? Project::ChannelSource::Video :
            asset.kind == Render::StaticMediaKind::Cubemap ? Project::ChannelSource::Cubemap :
            asset.kind == Render::StaticMediaKind::Volume ? Project::ChannelSource::Volume :
            Project::ChannelSource::Texture2D;
        catalog.emplace_back(Project::ShadertoyAsset { asset.path.stem().string(), kind, asset.path.extension().string() });
    }
    return catalog;
}

BrowserImport::BrowserImport(ProjectSession& session) : session(session)
{
}

bool BrowserImport::prepare(const std::string_view json, std::vector<std::string>& warnings)
{
    auto converted = Project::importShadertoy(json, shadertoyCatalog(session));
    warnings = std::move(converted.warnings);
    if (converted.project.metadata.createdDate.empty())
        warnings.emplace_back("info.date: creation date is missing or invalid in the incoming project");
    if (!session.getPath().empty() && session.isDirty())
        session.save(session.getPath());
    candidate = std::move(converted.project);
    return session.getPath().empty() && session.isDirty();
}

Project::ShadertoyExport BrowserImport::exportProject() const
{
    return Project::exportShadertoy(session.getProject(), shadertoyCatalog(session));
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
    if (request.method != "export_project" && request.method != "import_project")
    {
        server.respond(request.token, "error", "Operation is not supported");
        return std::nullopt;
    }
    try
    {
        if (request.method == "import_project")
        {
            const auto result = importer.exportProject();
            for (const auto& warning : result.warnings)
                std::cerr << "Browser Bridge: " << warning << '\n';
            server.respond(request.token, "success", {}, result.json);
            return false;
        }
        // Temporary diagnostic capture of the incoming JSON, enabled only when needed:
        // std::ofstream capture("/tmp/fragmentoy-shadertoy-import.json", std::ios::binary | std::ios::trunc);
        // capture << request.project;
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
        if (request.method == "import_project")
        {
            std::cerr << "Browser Bridge: project export failed\n";
            server.respond(request.token, "error", "Cannot export current project");
        }
        else
        {
            importer.cancel();
            std::cerr << "Browser Bridge: project import or save failed\n";
            server.respond(request.token, "error", "Cannot import project or save current project");
        }
        return std::nullopt;
    }
}

}
