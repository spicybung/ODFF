#pragma once
#include "Ifp.h"
#include "ModelDocument.h"

namespace PedPose
{
    bool Compatible(const ModelDocument& document);
    bool Preview(const ModelDocument& source, const Ifp::Clip& clip, int frame, bool onGround,
                 ModelData& model, std::string& error);
    bool Apply(ModelDocument& document, const Ifp::Clip& clip, int frame, bool onGround, std::string& error);
    bool Restore(ModelDocument& document, std::string& error);
}
