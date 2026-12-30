#pragma once
#include "Scene.h"

class Sprites
{
  public:
    bool Load()
    {
        static const unsigned char bytes[] = {
#include "Sprites.inl"
        };
        std::string error;
        return TxdReader::LoadBytes({bytes, bytes + sizeof(bytes)}, dictionary, error);
    }

    const TxdTextureInfo* Find(const std::string& name) const
    {
        const auto* sprite = Scene::FindTexture(&dictionary, name);
        return sprite ? sprite : Scene::FindTexture(&dictionary, "coronastar");
    }

  private:
    TxdData dictionary;
};
