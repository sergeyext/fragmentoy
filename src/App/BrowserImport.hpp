#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "BrowserBridge/Server.hpp"
#include "BrowserImportChoice.h"
#include "BrowserImportResult.h"
#include "ProjectSession.hpp"
#include "Project/ShadertoyImport.hpp"


namespace Ftoy::App
{
class BrowserImport
{
public:
    explicit BrowserImport(ProjectSession& session);
    // Converts before saving; returns true if an unsaved project requires a choice.
    bool prepare(std::string_view json, std::vector<std::string>& warnings);
    [[nodiscard]] Project::ShadertoyExport exportProject() const;
    BrowserImportResult finish(BrowserImportChoice choice, const std::function<BrowserImportResult()>& saveAs);
    void cancel();
    [[nodiscard]] bool isPending() const;

private:
    ProjectSession& session;
    std::optional<Project::Project> candidate;
};
// Returns true for a pending user choice, false on completion, or nullopt on failure.
std::optional<bool> handleBrowserImportRequest(BrowserImport& importer, BrowserBridge::Server& server,
    const BrowserBridge::Request& request, const std::function<void()>& resetForProject);
}
