#pragma once

#include <filesystem>
#include <string>
#include <vector>

class FileDialog
{
  public:
    static std::filesystem::path OpenIfp();
    static std::filesystem::path OpenIpl();
    static std::filesystem::path IdeFolder();
    static std::filesystem::path SavePawn(const std::string& name);
    static std::vector<std::filesystem::path> OpenDffFiles(bool multiple);
    static std::filesystem::path OpenTxdFile();
    static std::vector<std::filesystem::path> OpenColFiles();
    static std::filesystem::path SelectDffFolder();
    static std::filesystem::path SelectExportFolder();
    static std::filesystem::path SaveCol3File(const std::string& name);
    static std::filesystem::path SaveDffFile(const std::string& suggestedName);
    static std::filesystem::path OpenProjectFile();
    static std::filesystem::path SaveProjectFile(const std::string& suggestedName);
    static std::filesystem::path SaveTxdFile(const std::string& suggestedName);
    static std::filesystem::path OpenImageFile();
    static std::filesystem::path SaveImageFile(const std::string& suggestedName);
};
