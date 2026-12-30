#include "PedPose.h"
#include "DffExporter.h"
#include "RenderWareReader.h"
#include <cassert>
#include <chrono>
#include <iostream>

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        return 1;
    }
    std::vector<Ifp::Clip> clips;
    std::string error;
    if (!Ifp::Load(argv[1], clips, error))
    {
        throw std::runtime_error(error);
    }
    auto clip =
        std::find_if(clips.begin(), clips.end(), [](const auto& item) { return item.name == "FLOOR_hit_f"; });
    assert(clip != clips.end());
    std::cout << clips.size() << " clips, " << clip->name << " frame " << clip->last << std::endl;
    for (int i = 2; i < argc; ++i)
    {
        ModelDocument document;
        document.sourcePath = argv[i];
        std::ifstream input(document.sourcePath, std::ios::binary);
        document.sourceBytes.assign(std::istreambuf_iterator<char>(input), {});
        const auto bytes = document.sourceBytes;
        RenderWareReader reader;
        DffValidationResult validation;
        if (!reader.ValidateBytes(bytes, validation))
        {
            throw std::runtime_error(validation.error);
        }
        document.loaded = reader.LoadBytes(bytes, document.model, error);
        assert(PedPose::Compatible(document));
        ModelData preview;
        for (int frame = 0; frame <= clip->last; ++frame)
        {
            if (!PedPose::Preview(document, *clip, frame, true, preview, error))
            {
                throw std::runtime_error(error);
            }
        }
        assert(document.sourceBytes == bytes);
        if (!PedPose::Apply(document, *clip, clip->last, true, error))
        {
            throw std::runtime_error(error);
        }
        const auto pose = document.sourceBytes;
        if (!reader.ValidateBytes(pose, validation))
        {
            throw std::runtime_error(validation.error);
        }
        assert(document.model.frames.size() == 1 && !document.model.geometries[0].skinStart);
        assert(PedPose::Apply(document, *clip, clip->last, true, error) && document.sourceBytes == pose);
        auto output =
            std::filesystem::temp_directory_path() /
            ("pose-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".dff");
        if (!DffExporter().ExportDocument(document, output, error))
        {
            throw std::runtime_error(error);
        }
        ModelData result;
        assert(reader.LoadDff(output, result, error));
        assert(result.bounds.minimum.z == 0 && result.bounds.Size().z < result.bounds.Size().y);
        auto size = result.bounds.Size();
        std::cout << argv[i] << " " << size.x << " x " << size.y << " x " << size.z << std::endl;
        std::filesystem::remove(output);
        assert(PedPose::Restore(document, error) && document.sourceBytes == bytes);
    }
}
