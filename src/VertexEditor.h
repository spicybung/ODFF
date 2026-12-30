#pragma once

#include "ModelDocument.h"
#include "VertexMove.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <utility>
#include <vector>

enum class VertexEditTool
{
    Paint,
    Select,
    Box,
    Sample
};

struct VertexReference
{
    std::size_t geometry = 0;
    std::size_t vertex = 0;
};

struct VertexBrushHit
{
    VertexReference reference;
    float weight = 0.0f;
};

struct VertexScreenPoint
{
    float x = 0.0f;
    float y = 0.0f;
    float depth = 0.0f;
};

class VertexOcclusionGrid
{
  public:
    VertexOcclusionGrid(float width, float height)
        : columns(std::max(1, static_cast<int>(std::ceil(width / TileSize)))),
          rows(std::max(1, static_cast<int>(std::ceil(height / TileSize)))),
          cells(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows))
    {
    }

    void AddTriangle(VertexScreenPoint a, VertexScreenPoint b, VertexScreenPoint c)
    {
        if (a.depth <= 0.0f || b.depth <= 0.0f || c.depth <= 0.0f)
        {
            return;
        }
        const float denominator = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
        if (!std::isfinite(denominator) || std::abs(denominator) < 0.000001f)
        {
            return;
        }
        const float minimumX = std::min({a.x, b.x, c.x});
        const float maximumX = std::max({a.x, b.x, c.x});
        const float minimumY = std::min({a.y, b.y, c.y});
        const float maximumY = std::max({a.y, b.y, c.y});
        if (maximumX < 0.0f || maximumY < 0.0f || minimumX > columns * TileSize || minimumY > rows * TileSize)
        {
            return;
        }
        const int firstColumn = Tile(minimumX, columns);
        const int lastColumn = Tile(maximumX, columns);
        const int firstRow = Tile(minimumY, rows);
        const int lastRow = Tile(maximumY, rows);
        const std::size_t index = triangles.size();
        triangles.push_back({a, b, c, denominator});
        for (int row = firstRow; row <= lastRow; ++row)
        {
            for (int column = firstColumn; column <= lastColumn; ++column)
            {
                cells[static_cast<std::size_t>(row * columns + column)].push_back(index);
            }
        }
    }

    bool IsVisible(const VertexScreenPoint& point, float tolerance) const
    {
        const auto& candidates =
            cells[static_cast<std::size_t>(Tile(point.y, rows) * columns + Tile(point.x, columns))];
        for (std::size_t index : candidates)
        {
            const Triangle& triangle = triangles[index];
            const float a = ((triangle.b.y - triangle.c.y) * (point.x - triangle.c.x) +
                             (triangle.c.x - triangle.b.x) * (point.y - triangle.c.y)) /
                            triangle.denominator;
            const float b = ((triangle.c.y - triangle.a.y) * (point.x - triangle.c.x) +
                             (triangle.a.x - triangle.c.x) * (point.y - triangle.c.y)) /
                            triangle.denominator;
            const float c = 1.0f - a - b;
            constexpr float edgeTolerance = 0.00001f;
            if (a < -edgeTolerance || b < -edgeTolerance || c < -edgeTolerance)
            {
                continue;
            }
            const float inverseDepth = a / triangle.a.depth + b / triangle.b.depth + c / triangle.c.depth;
            if (inverseDepth > 0.0f && 1.0f / inverseDepth < point.depth - tolerance)
            {
                return false;
            }
        }
        return true;
    }

  private:
    struct Triangle
    {
        VertexScreenPoint a;
        VertexScreenPoint b;
        VertexScreenPoint c;
        float denominator = 0.0f;
    };

    static constexpr float TileSize = 64.0f;
    int columns = 1;
    int rows = 1;
    std::vector<Triangle> triangles;
    std::vector<std::vector<std::size_t>> cells;

    static int Tile(float coordinate, int count)
    {
        return static_cast<int>(std::clamp(coordinate / TileSize, 0.0f, static_cast<float>(count - 1)));
    }
};

class VertexEditorState
{
  public:
    VertexMove move;
    VertexEditTool tool = VertexEditTool::Paint;
    int activeGeometry = -1;
    float strength = 1.0f;
    float hardness = 0.65f;
    bool selectedOnly = false;
    bool dragging = false;
    Vec2 dragStart{};
    Vec2 previousBrush{};
    int selectionOperation = 0;
    bool undoLimitReached = false;

    void Bind(ModelDocument& document)
    {
        if (owner == &document && sourceIdentity == document.sourceBytes.data() &&
            selection.size() == document.model.geometries.size())
        {
            bool sizesMatch = true;
            for (std::size_t index = 0; index < selection.size(); ++index)
            {
                sizesMatch =
                    sizesMatch && selection[index].size() == document.model.geometries[index].vertices.size();
            }
            if (sizesMatch)
            {
                return;
            }
        }
        *this = {};
        owner = &document;
        sourceIdentity = document.sourceBytes.data();
        selection.resize(document.model.geometries.size());
        for (std::size_t index = 0; index < selection.size(); ++index)
        {
            selection[index].resize(document.model.geometries[index].vertices.size(), 0);
        }
    }

    bool InActiveGeometry(std::size_t geometry) const
    {
        return activeGeometry < 0 || geometry == static_cast<std::size_t>(activeGeometry);
    }

    bool IsSelected(VertexReference reference) const
    {
        return reference.geometry < selection.size() &&
               reference.vertex < selection[reference.geometry].size() &&
               selection[reference.geometry][reference.vertex] != 0;
    }

    void Select(VertexReference reference, bool value)
    {
        if (reference.geometry < selection.size() && reference.vertex < selection[reference.geometry].size())
        {
            selection[reference.geometry][reference.vertex] = value ? 1 : 0;
        }
    }

    void SelectAll(bool value)
    {
        for (std::size_t geometry = 0; geometry < selection.size(); ++geometry)
        {
            if (InActiveGeometry(geometry))
            {
                std::fill(selection[geometry].begin(), selection[geometry].end(),
                          static_cast<std::uint8_t>(value ? 1 : 0));
            }
        }
    }

    std::size_t SelectedCount() const
    {
        std::size_t count = 0;
        for (std::size_t geometry = 0; geometry < selection.size(); ++geometry)
        {
            if (InActiveGeometry(geometry))
            {
                count += static_cast<std::size_t>(
                    std::count(selection[geometry].begin(), selection[geometry].end(), 1));
            }
        }
        return count;
    }

    static bool ColorsEqual(const Color4& left, const Color4& right)
    {
        return left.r == right.r && left.g == right.g && left.b == right.b && left.a == right.a;
    }

    static Color4 Blend(const Color4& from, const Color4& to, float amount)
    {
        amount = std::clamp(amount, 0.0f, 1.0f);
        auto channel = [amount](std::uint8_t a, std::uint8_t b) {
            return static_cast<std::uint8_t>(
                std::lround(static_cast<float>(a) + (static_cast<float>(b) - a) * amount));
        };
        return {channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b), channel(from.a, to.a)};
    }

    static float BrushWeight(float distance, float radius, float brushHardness, float brushStrength)
    {
        if (radius <= 0.0f || distance >= radius)
        {
            return 0.0f;
        }
        const float innerRadius = radius * std::clamp(brushHardness, 0.0f, 1.0f);
        if (distance <= innerRadius || innerRadius >= radius)
        {
            return std::clamp(brushStrength, 0.0f, 1.0f);
        }
        const float fraction = (distance - innerRadius) / (radius - innerRadius);
        const float smooth = fraction * fraction * (3.0f - 2.0f * fraction);
        return (1.0f - smooth) * std::clamp(brushStrength, 0.0f, 1.0f);
    }

    static bool ReadColor(const ModelDocument& document, VertexReference reference, bool night, Color4& color)
    {
        if (reference.geometry >= document.model.geometries.size())
        {
            return false;
        }
        const Geometry& geometry = document.model.geometries[reference.geometry];
        const auto& colors = night ? geometry.nightColors : geometry.colors;
        if (colors.size() != geometry.vertices.size() || reference.vertex >= colors.size())
        {
            return false;
        }
        color = colors[reference.vertex];
        return true;
    }

    void BeginStroke(ModelDocument& document)
    {
        Bind(document);
        EndStroke(document);
        strokeActive = true;
        pending = {};
        pending.vertexModifiedBefore = document.vertexColorStateModified;
        coverage.clear();
        coverage.resize(document.model.geometries.size());
    }

    bool ApplyBrush(ModelDocument& document, const std::vector<VertexBrushHit>& hits, bool night,
                    const Color4& color)
    {
        if (!strokeActive)
        {
            BeginStroke(document);
        }
        bool changed = false;
        for (const VertexBrushHit& hit : hits)
        {
            const VertexReference reference = hit.reference;
            if (reference.geometry >= document.model.geometries.size() ||
                !InActiveGeometry(reference.geometry) || (selectedOnly && !IsSelected(reference)))
            {
                continue;
            }
            Geometry& geometry = document.model.geometries[reference.geometry];
            if (reference.vertex >= geometry.vertices.size() || hit.weight <= 0.0f)
            {
                continue;
            }
            auto& weights = coverage[reference.geometry];
            if (weights.empty())
            {
                weights.resize(geometry.vertices.size(), 0.0f);
            }
            const float weight = std::clamp(hit.weight, 0.0f, 1.0f);
            if (weight <= weights[reference.vertex])
            {
                continue;
            }
            ColorState& before = CaptureBefore(document, reference.geometry);
            const auto& originalColors = night ? before.night : before.day;
            Color4 original = DefaultColor(before, night, reference.vertex, geometry.vertices.size());
            if (originalColors.size() == geometry.vertices.size())
            {
                original = originalColors[reference.vertex];
            }
            const Color4 blended = Blend(original, color, weight);
            auto& colors = night ? geometry.nightColors : geometry.colors;
            const bool missing = colors.size() != geometry.vertices.size();
            if (missing)
            {
                CreateColors(geometry, night);
            }
            if (missing || !ColorsEqual(colors[reference.vertex], blended))
            {
                colors[reference.vertex] = blended;
                if (!night)
                {
                    geometry.flags |= 0x0008u;
                }
                changed = true;
            }
            weights[reference.vertex] = weight;
        }
        if (changed)
        {
            document.vertexColorStateModified = true;
            document.hasUnsavedChanges = true;
            document.showNightVertexColors = night;
            pending.changed = true;
        }
        return changed;
    }

    void EndStroke(ModelDocument& document)
    {
        if (!strokeActive)
        {
            return;
        }
        strokeActive = false;
        coverage.clear();
        if (!pending.changed)
        {
            pending = {};
            return;
        }
        for (const ColorState& before : pending.before)
        {
            pending.after.push_back(Snapshot(document, before.geometry));
        }
        pending.vertexModifiedAfter = document.vertexColorStateModified;
        redo.clear();
        undo.push_back(std::move(pending));
        pending = {};
        TrimHistory();
    }

    bool FillSelected(ModelDocument& document, bool night, const Color4& color)
    {
        BeginStroke(document);
        std::vector<VertexBrushHit> hits;
        for (std::size_t geometry = 0; geometry < selection.size(); ++geometry)
        {
            if (!InActiveGeometry(geometry))
            {
                continue;
            }
            for (std::size_t vertex = 0; vertex < selection[geometry].size(); ++vertex)
            {
                if (selection[geometry][vertex])
                {
                    hits.push_back({{geometry, vertex}, 1.0f});
                }
            }
        }
        const bool changed = ApplyBrush(document, hits, night, color);
        EndStroke(document);
        return changed;
    }

    bool CanCopy(const ModelDocument& document, bool fromNight) const
    {
        for (std::size_t index = 0; index < document.model.geometries.size(); ++index)
        {
            const Geometry& geometry = document.model.geometries[index];
            const auto& source = fromNight ? geometry.nightColors : geometry.colors;
            if (InActiveGeometry(index) && !geometry.vertices.empty() &&
                source.size() == geometry.vertices.size())
            {
                if (!selectedOnly || std::any_of(selection[index].begin(), selection[index].end(),
                                                 [](std::uint8_t value) { return value != 0; }))
                {
                    return true;
                }
            }
        }
        return false;
    }

    bool CopyColors(ModelDocument& document, bool fromNight)
    {
        BeginStroke(document);
        for (std::size_t index = 0; index < document.model.geometries.size(); ++index)
        {
            Geometry& geometry = document.model.geometries[index];
            const auto& source = fromNight ? geometry.nightColors : geometry.colors;
            if (!InActiveGeometry(index) || geometry.vertices.empty() ||
                source.size() != geometry.vertices.size())
            {
                continue;
            }
            for (std::size_t vertex = 0; vertex < geometry.vertices.size(); ++vertex)
            {
                if (selectedOnly && !IsSelected({index, vertex}))
                {
                    continue;
                }
                auto& destination = fromNight ? geometry.colors : geometry.nightColors;
                const bool missing = destination.size() != geometry.vertices.size();
                if (missing || !ColorsEqual(destination[vertex], source[vertex]))
                {
                    CaptureBefore(document, index);
                    if (missing)
                    {
                        CreateColors(geometry, !fromNight);
                    }
                    destination[vertex] = source[vertex];
                    if (fromNight)
                    {
                        geometry.flags |= 0x0008u;
                    }
                    pending.changed = true;
                }
            }
        }
        const bool changed = pending.changed;
        if (changed)
        {
            document.vertexColorStateModified = true;
            document.hasUnsavedChanges = true;
        }
        EndStroke(document);
        return changed;
    }

    bool CanUndo() const
    {
        return !undo.empty();
    }
    bool CanRedo() const
    {
        return !redo.empty();
    }

    bool Undo(ModelDocument& document)
    {
        EndStroke(document);
        if (undo.empty())
        {
            return false;
        }
        HistoryEntry entry = std::move(undo.back());
        undo.pop_back();
        Restore(document, entry.before, entry.vertexModifiedBefore);
        redo.push_back(std::move(entry));
        return true;
    }

    bool Redo(ModelDocument& document)
    {
        EndStroke(document);
        if (redo.empty())
        {
            return false;
        }
        HistoryEntry entry = std::move(redo.back());
        redo.pop_back();
        Restore(document, entry.after, entry.vertexModifiedAfter);
        undo.push_back(std::move(entry));
        return true;
    }

  private:
    struct ColorState
    {
        std::size_t geometry = 0;
        std::vector<Color4> day;
        std::vector<Color4> night;
        std::uint16_t flags = 0;
    };

    struct HistoryEntry
    {
        std::vector<ColorState> before;
        std::vector<ColorState> after;
        bool vertexModifiedBefore = false;
        bool vertexModifiedAfter = false;
        bool changed = false;
    };

    ModelDocument* owner = nullptr;
    const std::uint8_t* sourceIdentity = nullptr;
    std::vector<std::vector<std::uint8_t>> selection;
    std::vector<std::vector<float>> coverage;
    bool strokeActive = false;
    HistoryEntry pending;
    std::deque<HistoryEntry> undo;
    std::deque<HistoryEntry> redo;
    static constexpr std::size_t MaximumHistorySteps = 32;
    static constexpr std::size_t MaximumHistoryBytes = 128u * 1024u * 1024u;

    static ColorState Snapshot(const ModelDocument& document, std::size_t index)
    {
        const Geometry& geometry = document.model.geometries[index];
        return {index, geometry.colors, geometry.nightColors, geometry.flags};
    }

    ColorState& CaptureBefore(const ModelDocument& document, std::size_t index)
    {
        for (ColorState& state : pending.before)
        {
            if (state.geometry == index)
            {
                return state;
            }
        }
        pending.before.push_back(Snapshot(document, index));
        return pending.before.back();
    }

    static Color4 DefaultColor(const ColorState& state, bool night, std::size_t vertex, std::size_t count)
    {
        if (night && state.day.size() == count)
        {
            return state.day[vertex];
        }
        return night ? Color4{96, 96, 112, 255} : Color4{255, 255, 255, 255};
    }

    static void CreateColors(Geometry& geometry, bool night)
    {
        if (night && geometry.colors.size() == geometry.vertices.size())
        {
            geometry.nightColors = geometry.colors;
        }
        else
        {
            auto& colors = night ? geometry.nightColors : geometry.colors;
            colors.assign(geometry.vertices.size(),
                          night ? Color4{96, 96, 112, 255} : Color4{255, 255, 255, 255});
        }
    }

    static void Restore(ModelDocument& document, const std::vector<ColorState>& states, bool modified)
    {
        for (const ColorState& state : states)
        {
            Geometry& geometry = document.model.geometries.at(state.geometry);
            geometry.colors = state.day;
            geometry.nightColors = state.night;
            geometry.flags = state.flags;
        }
        document.vertexColorStateModified = modified;
        document.hasUnsavedChanges = true;
    }

    void TrimHistory()
    {
        auto bytesIn = [](const HistoryEntry& entry) {
            std::size_t bytes = 0;
            for (const auto* states : {&entry.before, &entry.after})
            {
                for (const ColorState& state : *states)
                {
                    bytes += (state.day.size() + state.night.size()) * sizeof(Color4);
                }
            }
            return bytes;
        };
        std::size_t bytes = 0;
        for (const HistoryEntry& entry : undo)
        {
            bytes += bytesIn(entry);
        }
        undoLimitReached = false;
        while (!undo.empty() && (undo.size() > MaximumHistorySteps || bytes > MaximumHistoryBytes))
        {
            bytes -= bytesIn(undo.front());
            undo.pop_front();
            undoLimitReached = true;
        }
    }
};
