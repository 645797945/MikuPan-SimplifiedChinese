#include "mikupan/ui/mikupan_rml_mode_select.h"

#include "main/glob.h"
#include "mikupan/io/mikupan_controller.h"
#include "mikupan/io/mikupan_file.h"
#include "mikupan/mikupan_i18n.h"
#include "mikupan/mikupan_utils.h"
#include "mikupan/ui/mikupan_rmlui.h"
#include "mikupan/xbox/mikupan_xbox_import.h"

#include "RmlUi/Core.h"
#include "RmlUi/Core/ElementDocument.h"
#include "RmlUi/Core/EventListener.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{

constexpr int GalleryImageCount = 20;
constexpr int GalleryColumns = 5;
constexpr int GalleryCommandOpen = 100;
constexpr int GalleryCommandBack = 101;

class ModeSelectListener final : public Rml::EventListener
{
public:
    ModeSelectListener(int in_selection, int in_command)
        : selection(in_selection), command(in_command)
    {
    }

    void ProcessEvent(Rml::Event& event) override;

private:
    int selection = -1;
    int command = MIKUPAN_RML_MODE_SELECT_COMMAND_NONE;
};

class GalleryListener final : public Rml::EventListener
{
public:
    GalleryListener(int index, int command)
        : m_index(index), m_command(command)
    {
    }

    void ProcessEvent(Rml::Event& event) override;

private:
    int m_index = -1;
    int m_command = 0;
};

struct ModeSelectState
{
    Rml::Context* context = nullptr;
    Rml::ElementDocument* document = nullptr;
    Rml::Element* root = nullptr;
    Rml::Element* battle_costume = nullptr;
    Rml::Element* main_panel = nullptr;
    Rml::Element* story_panel = nullptr;
    Rml::Element* gallery_panel = nullptr;
    Rml::Element* main_menu = nullptr;
    Rml::Element* story_menu = nullptr;
    Rml::Element* gallery_menu = nullptr;
    Rml::Element* gallery_grid_view = nullptr;
    Rml::Element* gallery_native_frame = nullptr;
    Rml::Element* gallery_scroll = nullptr;
    Rml::Element* gallery_picture_view = nullptr;
    Rml::Element* gallery_picture = nullptr;
    Rml::Element* gallery_enlarge_hint = nullptr;
    Rml::Element* gallery_header = nullptr;
    Rml::Element* gallery_back_button = nullptr;
    Rml::Element* gallery_close_picture_button = nullptr;
    Rml::Element* message_box = nullptr;
    Rml::Element* message_text = nullptr;
    std::array<Rml::Element*, 6> main_buttons{};
    std::array<Rml::Element*, 5> story_rows{};
    std::array<Rml::Element*, 5> story_hits{};
    std::array<Rml::Element*, GalleryImageCount> gallery_thumbnails{};
    std::array<Rml::Element*, GalleryImageCount> gallery_thumbnail_images{};
    std::array<Rml::Element*, 6> main_messages{};
    std::array<Rml::Element*, 5> story_messages{};
    std::array<std::array<Rml::Element*, 6>, 3> story_value_options{};
    std::array<Rml::Element*, 3> story_left_arrows{};
    std::array<Rml::Element*, 3> story_right_arrows{};
    std::vector<std::unique_ptr<Rml::EventListener>> listeners;
    std::vector<std::unique_ptr<Rml::EventListener>> gallery_listeners;
    int queued_selection = -1;
    int queued_command = MIKUPAN_RML_MODE_SELECT_COMMAND_NONE;
    bool initialized = false;
    bool visible = false;
    bool shown_last_frame = false;
    int active_panel = -1;
    int main_selection = -1;
    int story_selection = -1;
    int story_editing = -1;
    int story_first_enabled = -1;
    int story_costume_number = -1;
    bool story_fatal_media_missing = false;
    int battle_costume_number = -1;
    int main_gallery_unlocked = -1;
    int main_gallery_assets_ready = -1;
    int message_panel = -1;
    int message_selection = -1;
    std::array<int, 3> story_values = {-1, -1, -1};
    std::array<int, 3> story_value_counts = {-1, -1, -1};
    int gallery_selection = 0;
    int gallery_drawn_selection = -1;
    bool gallery_viewing_picture = false;
    bool gallery_return_requested = false;
    bool gallery_assets_assigned = false;
    std::string gallery_grid_controls;
    std::string gallery_picture_controls;
    std::string gallery_picture_source;
    float main_opacity = -1.0f;
    float story_opacity = -1.0f;
    float battle_opacity = -1.0f;
    float gallery_opacity = -1.0f;
    float message_opacity = -1.0f;
};

ModeSelectState g_mode_select;

constexpr int XboxCostumeOption = 4;
constexpr std::array<int, 3> story_value_capacity = {6, 3, XboxCostumeOption + 1};

Rml::Element* GetElement(const char* id)
{
    return g_mode_select.document != nullptr
        ? g_mode_select.document->GetElementById(id)
        : nullptr;
}

void SetClass(Rml::Element* element, const char* class_name, bool enabled)
{
    if (element != nullptr && element->IsClassSet(class_name) != enabled)
    {
        element->SetClass(class_name, enabled);
    }
}

void SetHidden(Rml::Element* element, bool hidden)
{
    SetClass(element, "hidden", hidden);
}

void SetPanelHidden(Rml::Element* element, bool hidden)
{
    SetClass(element, "mode-select-panel-hidden", hidden);
}

void SetOpacity(Rml::Element* element, float opacity)
{
    if (element == nullptr)
    {
        return;
    }

    char value[32];
    std::snprintf(value, sizeof(value), "%.4f", std::clamp(opacity, 0.0f, 1.0f));
    element->SetProperty("opacity", value);
}

void AddListener(Rml::Element* element,
                 Rml::EventId event_id,
                 int selection,
                 int command)
{
    if (element == nullptr)
    {
        return;
    }

    auto listener = std::make_unique<ModeSelectListener>(selection, command);
    element->AddEventListener(event_id, listener.get());
    g_mode_select.listeners.push_back(std::move(listener));
}

void AddGalleryListener(Rml::Element* element, int index, int command, Rml::EventId event_id)
{
    if (element == nullptr)
    {
        return;
    }
    auto listener = std::make_unique<GalleryListener>(index, command);
    element->AddEventListener(event_id, listener.get());
    g_mode_select.gallery_listeners.push_back(std::move(listener));
}

void QueueAction(int selection, int command)
{
    if (selection >= 0)
    {
        g_mode_select.queued_selection = selection;
    }
    if (command != MIKUPAN_RML_MODE_SELECT_COMMAND_NONE)
    {
        g_mode_select.queued_command = command;
    }
}

void ModeSelectListener::ProcessEvent(Rml::Event& event)
{
    (void) event;
    QueueAction(selection, command);
}

void GalleryListener::ProcessEvent(Rml::Event& event)
{
    if (event.GetId() == Rml::EventId::Mouseover && m_index >= 0)
    {
        g_mode_select.gallery_selection = m_index;
    }

    if (event.GetId() == Rml::EventId::Click)
    {
        if (m_index >= 0)
        {
            g_mode_select.gallery_selection = m_index;
        }
        if (m_command == GalleryCommandOpen)
        {
            g_mode_select.gallery_viewing_picture = true;
        }
        else if (m_command == GalleryCommandBack)
        {
            MikuPan_RmlModeSelectGalleryBack();
        }
    }
}

void RequestVisible()
{
    g_mode_select.shown_last_frame = true;
    if (g_mode_select.document == nullptr || g_mode_select.root == nullptr)
    {
        return;
    }

    SetHidden(g_mode_select.root, false);
    if (!g_mode_select.visible)
    {
        g_mode_select.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
        g_mode_select.visible = true;
    }
}

void HideDocument()
{
    if (!g_mode_select.visible || g_mode_select.document == nullptr)
    {
        return;
    }

    g_mode_select.visible = false;
    g_mode_select.document->Hide();
}

template <std::size_t N>
void SetActiveElement(const std::array<Rml::Element*, N>& elements, int active_index)
{
    for (int index = 0; index < static_cast<int>(N); index++)
    {
        SetHidden(elements[index], index != active_index);
    }
}

void SetMessage(bool story, int selection)
{
    const int panel = story ? 1 : 0;
    if (g_mode_select.message_panel == panel
        && g_mode_select.message_selection == selection)
    {
        return;
    }

    SetActiveElement(g_mode_select.main_messages, story ? -1 : selection);
    SetActiveElement(g_mode_select.story_messages, story ? selection : -1);
    g_mode_select.message_panel = panel;
    g_mode_select.message_selection = selection;
}

void UpdateStoryDifficultyMessage()
{
    if (Rml::Element* message = g_mode_select.story_messages[1])
    {
        message->SetInnerRML(MikuPan_Translate(g_mode_select.story_fatal_media_missing
            ? "FATAL requires the Japanese Xbox ISO or game files in the binary folder."
            : "Choose the game difficulty."));
    }
}

void SetStoryValue(int row, int value, int count)
{
    if (row < 0 || row >= static_cast<int>(g_mode_select.story_value_options.size()))
    {
        return;
    }

    const int capacity = story_value_capacity[row];
    const int visible_count = std::clamp(count, 1, capacity);
    const int selected = std::clamp(value, 0, visible_count - 1);
    if (g_mode_select.story_values[row] == selected
        && g_mode_select.story_value_counts[row] == visible_count)
    {
        return;
    }

    for (int index = 0; index < capacity; index++)
    {
        SetHidden(g_mode_select.story_value_options[row][index], index != selected);
    }
    g_mode_select.story_values[row] = selected;
    g_mode_select.story_value_counts[row] = visible_count;
}

void UpdateGalleryPicture()
{
    if (g_mode_select.gallery_picture == nullptr)
    {
        return;
    }
    const std::string picture_name = "picture-"
        + (g_mode_select.gallery_selection < 9 ? std::string("0") : std::string())
        + std::to_string(g_mode_select.gallery_selection + 1) + ".png";
    const std::string source = "mikupan-xbox-gallery://" + picture_name;
    if (g_mode_select.gallery_picture_source != source)
    {
        g_mode_select.gallery_picture->SetAttribute("src", source);
        g_mode_select.gallery_picture_source = source;
    }
}

void SetGalleryThumbnail(int index, bool selected)
{
    if (index < 0)
        return;

    char path[72];
    std::snprintf(path, sizeof(path), "mikupan-xbox-gallery://thumbnail-%s%02d.png",
                  selected ? "selected-" : "", index);
    g_mode_select.gallery_thumbnail_images[index]->SetAttribute("src", path);
    SetClass(g_mode_select.gallery_thumbnails[index], "selected", selected);
}

std::string GalleryButtonGlyph(int button)
{
    if (MikuPan_GamepadPromptsActive())
    {
        const auto binding = mikupan_controller_map[button];
        if (binding.kind == MIKUPAN_CONTROLLER_BIND_BUTTON)
        {
            return MikuPan_RmlGamepadGlyph(static_cast<SDL_GamepadButton>(binding.code));
        }
        if (binding.kind == MIKUPAN_CONTROLLER_BIND_AXIS)
        {
            return MikuPan_RmlGamepadAxisGlyph(static_cast<SDL_GamepadAxis>(binding.code));
        }
    }
    return MikuPan_RmlKeyGlyph(MikuPan_GetButtonPrompt(button).text);
}

void SyncGallery()
{
    if (g_mode_select.active_panel != 2)
    {
        g_mode_select.gallery_selection = 0;
    }
    RequestVisible();
    SetHidden(g_mode_select.battle_costume, true);
    SetPanelHidden(g_mode_select.main_panel, true);
    SetPanelHidden(g_mode_select.story_panel, true);
    SetHidden(g_mode_select.message_box, true);
    SetHidden(g_mode_select.gallery_panel, false);
    SetHidden(g_mode_select.gallery_grid_view, g_mode_select.gallery_viewing_picture);
    SetHidden(g_mode_select.gallery_picture_view, !g_mode_select.gallery_viewing_picture);

    if (!g_mode_select.gallery_assets_assigned)
    {
        for (int index = 0; index < GalleryImageCount; ++index)
        {
            SetGalleryThumbnail(index, false);
        }
        g_mode_select.gallery_native_frame->SetAttribute(
            "src", "mikupan-xbox-gallery://menu-frame.png");
        const bool scroll_ready = MikuPan::Xbox::GalleryScrollReady();
        SetHidden(g_mode_select.gallery_scroll, !scroll_ready);
        SetClass(g_mode_select.gallery_header, "fallback", !scroll_ready);
        if (scroll_ready)
        {
            g_mode_select.gallery_scroll->SetAttribute(
                "src", "mikupan-xbox-gallery://menu-scroll.png");
        }
        g_mode_select.gallery_assets_assigned = true;
    }
    if (g_mode_select.gallery_drawn_selection != g_mode_select.gallery_selection)
    {
        SetGalleryThumbnail(g_mode_select.gallery_drawn_selection, false);
        SetGalleryThumbnail(g_mode_select.gallery_selection, true);
        g_mode_select.gallery_drawn_selection = g_mode_select.gallery_selection;
    }
    if (g_mode_select.gallery_viewing_picture)
    {
        UpdateGalleryPicture();
    }

    if (g_mode_select.gallery_menu != nullptr
        && g_mode_select.gallery_opacity >= 0.0f)
    {
        SetOpacity(g_mode_select.gallery_menu, g_mode_select.gallery_opacity);
    }
    g_mode_select.active_panel = 2;
    const std::string enlarge = GalleryButtonGlyph(MIKUPAN_CONTROLLER_CROSS)
        + "&#160;" + MikuPan_Translate("Enlarge");
    if (g_mode_select.gallery_grid_controls != enlarge)
    {
        g_mode_select.gallery_enlarge_hint->SetInnerRML(enlarge);
        g_mode_select.gallery_grid_controls = enlarge;
    }

    const std::string back = GalleryButtonGlyph(MIKUPAN_CONTROLLER_TRIANGLE)
        + "&#160;" + MikuPan_Translate("Back");
    if (g_mode_select.gallery_picture_controls != back)
    {
        g_mode_select.gallery_back_button->SetInnerRML(back);
        g_mode_select.gallery_close_picture_button->SetInnerRML(back);
        g_mode_select.gallery_picture_controls = back;
    }
}

bool LoadDocument()
{
    char path[1024];
    if (!MikuPan_ResolveBasePath("resources/rml/mode_select.rml",
                                 path,
                                 sizeof(path)))
    {
        return false;
    }

    g_mode_select.document = g_mode_select.context->LoadDocument(path);
    if (g_mode_select.document == nullptr)
    {
        return false;
    }

    g_mode_select.root = GetElement("mode-select-root");
    g_mode_select.battle_costume = GetElement("mode-select-battle-costume");
    g_mode_select.main_panel = GetElement("mode-select-main-panel");
    g_mode_select.story_panel = GetElement("mode-select-story-panel");
    g_mode_select.gallery_panel = GetElement("mode-select-gallery-panel");
    g_mode_select.main_menu = GetElement("mode-select-main-menu");
    SetClass(g_mode_select.main_menu, "gallery-unlocked", false);
    g_mode_select.story_menu = GetElement("mode-select-story-menu");
    g_mode_select.gallery_menu = GetElement("mode-select-gallery-menu");
    g_mode_select.gallery_grid_view = GetElement("mode-select-gallery-grid-view");
    g_mode_select.gallery_native_frame = GetElement("mode-select-gallery-native-frame");
    g_mode_select.gallery_scroll = GetElement("mode-select-gallery-scroll");
    g_mode_select.gallery_picture_view = GetElement("mode-select-gallery-picture-view");
    g_mode_select.gallery_picture = GetElement("mode-select-gallery-picture");
    g_mode_select.gallery_enlarge_hint = GetElement("mode-select-gallery-enlarge-hint");
    g_mode_select.gallery_header = GetElement("mode-select-gallery-header");
    g_mode_select.gallery_back_button = GetElement("mode-select-gallery-back");
    g_mode_select.gallery_close_picture_button =
        GetElement("mode-select-gallery-close-picture");
    g_mode_select.message_box = GetElement("mode-select-message-box");
    g_mode_select.message_text = GetElement("mode-select-message-text");

    for (int index = 0; index < 5; index++)
    {
        const std::string story_row_id = "mode-select-story-row-" + std::to_string(index);
        const std::string story_hit_id = "mode-select-story-hit-" + std::to_string(index);
        const std::string story_message_id = "mode-select-message-story-" + std::to_string(index);
        g_mode_select.story_rows[index] = GetElement(story_row_id.c_str());
        g_mode_select.story_hits[index] = GetElement(story_hit_id.c_str());
        g_mode_select.story_messages[index] = GetElement(story_message_id.c_str());

        AddListener(g_mode_select.story_hits[index],
                    Rml::EventId::Mouseover,
                    index,
                    MIKUPAN_RML_MODE_SELECT_COMMAND_NONE);
        AddListener(g_mode_select.story_hits[index],
                    Rml::EventId::Click,
                    index,
                    MIKUPAN_RML_MODE_SELECT_COMMAND_CONFIRM);
    }

    for (int index = 0; index < 6; index++)
    {
        const std::string main_id = "mode-select-main-" + std::to_string(index);
        const std::string main_message_id = "mode-select-message-main-" + std::to_string(index);
        g_mode_select.main_buttons[index] = GetElement(main_id.c_str());
        g_mode_select.main_messages[index] = GetElement(main_message_id.c_str());

        AddListener(g_mode_select.main_buttons[index],
                    Rml::EventId::Mouseover,
                    index,
                    MIKUPAN_RML_MODE_SELECT_COMMAND_NONE);
        AddListener(g_mode_select.main_buttons[index],
                    Rml::EventId::Click,
                    index,
                    MIKUPAN_RML_MODE_SELECT_COMMAND_CONFIRM);
    }

    for (int index = 0; index < GalleryImageCount; ++index)
    {
        const std::string thumbnail_id =
            "mode-select-gallery-thumbnail-" + std::to_string(index);
        const std::string image_id =
            "mode-select-gallery-thumbnail-image-" + std::to_string(index);
        g_mode_select.gallery_thumbnails[index] = GetElement(thumbnail_id.c_str());
        g_mode_select.gallery_thumbnail_images[index] = GetElement(image_id.c_str());
        if (Rml::Element* thumbnail = g_mode_select.gallery_thumbnails[index])
        {
            thumbnail->SetProperty("left",
                std::to_string(65 + (index % GalleryColumns) * 105) + "dp");
            thumbnail->SetProperty("top",
                std::to_string(119 + (index / GalleryColumns) * 71) + "dp");
        }
        AddGalleryListener(g_mode_select.gallery_thumbnails[index], index, 0,
                           Rml::EventId::Mouseover);
        AddGalleryListener(g_mode_select.gallery_thumbnails[index], index,
                           GalleryCommandOpen, Rml::EventId::Click);
    }
    AddGalleryListener(g_mode_select.gallery_enlarge_hint, -1, GalleryCommandOpen,
                       Rml::EventId::Click);
    AddGalleryListener(g_mode_select.gallery_back_button, -1, GalleryCommandBack,
                       Rml::EventId::Click);
    AddGalleryListener(g_mode_select.gallery_close_picture_button, -1, GalleryCommandBack,
                       Rml::EventId::Click);

    for (int index = 0; index < 3; index++)
    {
        const std::string left_id = "mode-select-story-left-" + std::to_string(index);
        const std::string right_id = "mode-select-story-right-" + std::to_string(index);
        g_mode_select.story_left_arrows[index] = GetElement(left_id.c_str());
        g_mode_select.story_right_arrows[index] = GetElement(right_id.c_str());

        for (int value_index = 0; value_index < story_value_capacity[index]; value_index++)
        {
            const std::string value_id = "mode-select-story-value-"
                + std::to_string(index) + "-" + std::to_string(value_index);
            g_mode_select.story_value_options[index][value_index] = GetElement(value_id.c_str());
        }

        AddListener(g_mode_select.story_left_arrows[index],
                    Rml::EventId::Mouseover,
                    index,
                    MIKUPAN_RML_MODE_SELECT_COMMAND_NONE);
        AddListener(g_mode_select.story_left_arrows[index],
                    Rml::EventId::Click,
                    index,
                    MIKUPAN_RML_MODE_SELECT_COMMAND_LEFT);
        AddListener(g_mode_select.story_right_arrows[index],
                    Rml::EventId::Mouseover,
                    index,
                    MIKUPAN_RML_MODE_SELECT_COMMAND_NONE);
        AddListener(g_mode_select.story_right_arrows[index],
                    Rml::EventId::Click,
                    index,
                    MIKUPAN_RML_MODE_SELECT_COMMAND_RIGHT);
    }

    const bool messages_ready = std::all_of(
        g_mode_select.main_messages.begin(),
        g_mode_select.main_messages.end(),
        [](Rml::Element* element) { return element != nullptr; })
        && std::all_of(
            g_mode_select.story_messages.begin(),
            g_mode_select.story_messages.end(),
            [](Rml::Element* element) { return element != nullptr; });

    bool values_ready = true;
    for (int row = 0; row < 3; row++)
    {
        for (int value = 0; value < story_value_capacity[row]; value++)
        {
            values_ready = values_ready
                && g_mode_select.story_value_options[row][value] != nullptr;
        }
    }

    if (g_mode_select.root == nullptr
        || g_mode_select.main_panel == nullptr
        || g_mode_select.story_panel == nullptr
        || g_mode_select.gallery_panel == nullptr
        || g_mode_select.main_menu == nullptr
        || g_mode_select.story_menu == nullptr
        || g_mode_select.gallery_menu == nullptr
        || g_mode_select.gallery_grid_view == nullptr
        || g_mode_select.gallery_native_frame == nullptr
        || g_mode_select.gallery_scroll == nullptr
        || g_mode_select.gallery_picture_view == nullptr
        || g_mode_select.gallery_picture == nullptr
        || g_mode_select.gallery_enlarge_hint == nullptr
        || g_mode_select.gallery_header == nullptr
        || g_mode_select.gallery_back_button == nullptr
        || g_mode_select.gallery_close_picture_button == nullptr
        || g_mode_select.message_box == nullptr
        || g_mode_select.message_text == nullptr
        || std::any_of(g_mode_select.main_buttons.begin(), g_mode_select.main_buttons.end(),
                       [](Rml::Element* element) { return element == nullptr; })
        || std::any_of(g_mode_select.story_rows.begin(), g_mode_select.story_rows.end(),
                       [](Rml::Element* element) { return element == nullptr; })
        || std::any_of(g_mode_select.story_hits.begin(), g_mode_select.story_hits.end(),
                       [](Rml::Element* element) { return element == nullptr; })
        || !messages_ready
        || !values_ready)
    {
        return false;
    }
    if (std::any_of(g_mode_select.gallery_thumbnails.begin(),
                    g_mode_select.gallery_thumbnails.end(),
                    [](Rml::Element* element) { return element == nullptr; })
        || std::any_of(g_mode_select.gallery_thumbnail_images.begin(),
                       g_mode_select.gallery_thumbnail_images.end(),
                    [](Rml::Element* element) { return element == nullptr; }))
    {
        return false;
    }

    SetHidden(g_mode_select.root, true);
    SetHidden(g_mode_select.gallery_panel, true);
    SetClass(g_mode_select.main_menu, "gallery-unlocked", false);
    g_mode_select.document->Hide();
    return true;
}

void UpdateGalleryMenuText(bool unlocked, bool assets_ready)
{
    Rml::Element* button = g_mode_select.main_buttons[4];
    if (Rml::Element* label = button->QuerySelector(".mode-select-main-label"))
    {
        label->SetInnerRML(MikuPan_Translate(unlocked ? "Gallery" : "Exit to Title"));
    }
    const char* message = "Return to the title screen.";
    if (unlocked)
    {
        message = assets_ready
            ? "Browse various images."
            : "Gallery assets are missing. Put the Japanese Xbox ISO or Gallery files in the binary folder.";
    }
    g_mode_select.main_messages[4]->SetInnerRML(MikuPan_Translate(message));
}

void SyncMain(int selected_index,
              int gallery_unlocked,
              int gallery_assets_ready,
              float opacity)
{
    const bool unlocked = gallery_unlocked != 0;
    const bool assets_ready = gallery_assets_ready != 0;
    const int row_count = unlocked ? 6 : 5;
    const int selection = std::clamp(selected_index, 0, row_count - 1);
    RequestVisible();
    SetClass(g_mode_select.main_menu, "gallery-unlocked", unlocked);

    if (g_mode_select.main_gallery_unlocked != static_cast<int>(unlocked)
        || g_mode_select.main_gallery_assets_ready != static_cast<int>(assets_ready))
    {
        g_mode_select.message_panel = -1;
        g_mode_select.message_selection = -1;
        g_mode_select.main_gallery_unlocked = unlocked ? 1 : 0;
        g_mode_select.main_gallery_assets_ready = assets_ready ? 1 : 0;
        UpdateGalleryMenuText(unlocked, assets_ready);
    }

    if (g_mode_select.active_panel != 0)
    {
        SetHidden(g_mode_select.battle_costume, true);
        for (int index = 0; index < 5; index++)
        {
            SetClass(g_mode_select.story_rows[index], "selected", false);
            SetClass(g_mode_select.story_rows[index], "editing", false);
        }
        for (int index = 0; index < 3; index++)
        {
            SetClass(g_mode_select.story_left_arrows[index], "active", false);
            SetClass(g_mode_select.story_right_arrows[index], "active", false);
        }
        SetPanelHidden(g_mode_select.main_panel, false);
        SetPanelHidden(g_mode_select.story_panel, true);
        SetHidden(g_mode_select.gallery_panel, true);
        SetHidden(g_mode_select.message_box, false);
        g_mode_select.active_panel = 0;
        g_mode_select.main_selection = -1;
        g_mode_select.story_selection = -1;
        g_mode_select.story_editing = -1;
    }

    for (int index = 0; index < 6; ++index)
    {
        const bool visible = index < 5 || (index == 5 && unlocked);
        SetHidden(g_mode_select.main_buttons[index], !visible);
    }
    SetClass(g_mode_select.main_buttons[4], "disabled",
             unlocked && !assets_ready);

    if (g_mode_select.main_opacity != opacity)
    {
        SetOpacity(g_mode_select.main_panel, opacity);
        g_mode_select.main_opacity = opacity;
    }
    if (g_mode_select.message_opacity != opacity)
    {
        SetOpacity(g_mode_select.message_box, opacity);
        g_mode_select.message_opacity = opacity;
    }

    if (g_mode_select.main_selection != selection
        || (selection == 4 && g_mode_select.message_selection != selection))
    {
        for (int index = 0; index < 6; index++)
        {
            const bool unavailable_gallery =
                index == 4 && unlocked && !assets_ready;
            SetClass(g_mode_select.main_buttons[index], "selected",
                     index == selection && !unavailable_gallery);
        }
        g_mode_select.main_selection = selection;
    }

    SetMessage(false, selection);
}

void SyncStory(int selected_index,
               int editing,
               int first_enabled_index,
               int chapter,
               int difficulty,
               int costume_number,
               int fatal_unlocked,
               float opacity)
{
    constexpr int row_count = 5;
    const bool fatal_available = fatal_unlocked != 0 && MikuPan::Xbox::FatalStoryAssetsReady();
    const bool fatal_media_missing = fatal_unlocked != 0 && !fatal_available;
    const int difficulty_count = fatal_available ? 3 : 2;
    const int first_enabled = std::clamp(first_enabled_index, 0, row_count - 1);
    const int selection = std::clamp(selected_index, first_enabled, row_count - 1);
    const int editing_state = editing != 0 ? 1 : 0;
    RequestVisible();

    if (g_mode_select.active_panel != 1)
    {
        SetHidden(g_mode_select.battle_costume, true);
        for (int index = 0; index < 6; index++)
        {
            SetClass(g_mode_select.main_buttons[index], "selected", false);
        }
        SetPanelHidden(g_mode_select.main_panel, true);
        SetPanelHidden(g_mode_select.story_panel, false);
        SetHidden(g_mode_select.gallery_panel, true);
        SetHidden(g_mode_select.message_box, false);
        g_mode_select.active_panel = 1;
        g_mode_select.main_selection = -1;
        g_mode_select.story_selection = -1;
        g_mode_select.story_editing = -1;
        g_mode_select.story_first_enabled = -1;
    }

    if (g_mode_select.story_opacity != opacity)
    {
        SetOpacity(g_mode_select.story_menu, opacity);
        g_mode_select.story_opacity = opacity;
    }
    if (g_mode_select.message_opacity != opacity)
    {
        SetOpacity(g_mode_select.message_box, opacity);
        g_mode_select.message_opacity = opacity;
    }

    if (g_mode_select.story_selection != selection
        || g_mode_select.story_editing != editing_state
        || g_mode_select.story_first_enabled != first_enabled)
    {
        for (int index = 0; index < row_count; index++)
        {
            const bool disabled = index < first_enabled;
            const bool selected = index == selection;
            const bool is_editing = selected && editing_state != 0 && index < 3;
            SetClass(g_mode_select.story_rows[index], "disabled", disabled);
            SetClass(g_mode_select.story_rows[index], "selected", selected);
            SetClass(g_mode_select.story_rows[index], "editing", is_editing);
            SetClass(g_mode_select.story_hits[index], "disabled", disabled);
        }

        for (int index = 0; index < 3; index++)
        {
            const bool active = index == selection && editing_state != 0;
            const bool disabled = index < first_enabled;
            SetClass(g_mode_select.story_left_arrows[index], "active", active);
            SetClass(g_mode_select.story_left_arrows[index], "disabled", disabled);
            SetClass(g_mode_select.story_right_arrows[index], "active", active);
            SetClass(g_mode_select.story_right_arrows[index], "disabled", disabled);
        }

        g_mode_select.story_selection = selection;
        g_mode_select.story_editing = editing_state;
        g_mode_select.story_first_enabled = first_enabled;
    }

    SetStoryValue(0, chapter, story_value_capacity[0]);
    SetStoryValue(1, difficulty, difficulty_count);
    if (g_mode_select.story_fatal_media_missing != fatal_media_missing)
    {
        g_mode_select.story_fatal_media_missing = fatal_media_missing;
        UpdateStoryDifficultyMessage();
    }
    if (costume_number >= XboxCostumeOption && g_mode_select.story_costume_number != costume_number)
    {
        Rml::Element* option = g_mode_select.story_value_options[2][XboxCostumeOption];
        char label[96];
        std::snprintf(label, sizeof(label), MikuPan_Translate("Special Costume %d"),
                      costume_number);
        option->SetInnerRML(label);
        g_mode_select.story_costume_number = costume_number;
    }
    SetStoryValue(2, std::min(costume_number, XboxCostumeOption), story_value_capacity[2]);

    SetMessage(true, selection);
}

}

bool MikuPan_RmlModeSelectInit(Rml::Context* context)
{
    if (g_mode_select.initialized)
    {
        return true;
    }

    g_mode_select.context = context;
    if (context == nullptr || !LoadDocument())
    {
        g_mode_select = ModeSelectState();
        return false;
    }

    g_mode_select.initialized = true;
    MikuPan_RmlModeSelectApplyLanguage(MikuPan_GetUiLanguage());
    return true;
}

void MikuPan_RmlModeSelectStartFrame(void)
{
    if (!g_mode_select.initialized)
    {
        return;
    }

    if (!g_mode_select.shown_last_frame)
    {
        HideDocument();
    }
    g_mode_select.shown_last_frame = false;
}

void MikuPan_RmlModeSelectPrepareShutdown(void)
{
    g_mode_select.visible = false;
    g_mode_select.shown_last_frame = false;
}

void MikuPan_RmlModeSelectShutdown(void)
{
    g_mode_select = ModeSelectState();
}

bool MikuPan_RmlModeSelectHandleGalleryKey(int scancode, bool repeat)
{
    if (!g_mode_select.visible || g_mode_select.active_panel != 2
        || scancode == SDL_SCANCODE_UNKNOWN)
    {
        return false;
    }

    if (scancode == mikupan_keyboard_map[MIKUPAN_CONTROLLER_CROSS])
    {
        if (!repeat)
        {
            MikuPan_RmlModeSelectGalleryConfirm();
        }
        return true;
    }
    if (scancode == mikupan_keyboard_map[MIKUPAN_CONTROLLER_TRIANGLE])
    {
        if (!repeat)
        {
            MikuPan_RmlModeSelectGalleryBack();
        }
        return true;
    }

    constexpr std::array<std::pair<int, int>, 4> directions = {{
        {MIKUPAN_CONTROLLER_DPAD_UP, -GalleryColumns},
        {MIKUPAN_CONTROLLER_DPAD_DOWN, GalleryColumns},
        {MIKUPAN_CONTROLLER_DPAD_LEFT, -1},
        {MIKUPAN_CONTROLLER_DPAD_RIGHT, 1},
    }};
    for (const auto& [button, direction] : directions)
    {
        if (scancode == mikupan_keyboard_map[button])
        {
            MikuPan_RmlModeSelectGalleryNavigate(direction);
            return true;
        }
    }
    return false;
}

extern "C" {

int MikuPan_RmlModeSelectIsAvailable(void)
{
    return g_mode_select.initialized && g_mode_select.document != nullptr ? 1 : 0;
}

void MikuPan_RmlModeSelectShowMain(int selected_index,
                                   int gallery_unlocked,
                                   int gallery_assets_ready,
                                   float opacity)
{
    if (!g_mode_select.initialized)
    {
        return;
    }
    SyncMain(selected_index, gallery_unlocked, gallery_assets_ready, opacity);
}

void MikuPan_RmlModeSelectShowStory(int selected_index,
                                    int editing,
                                    int first_enabled_index,
                                    int chapter,
                                    int difficulty,
                                    int costume_number,
                                    int fatal_unlocked,
                                    float opacity)
{
    if (!g_mode_select.initialized)
    {
        return;
    }
    SyncStory(selected_index,
              editing,
              first_enabled_index,
              chapter,
              difficulty,
              costume_number,
              fatal_unlocked,
              opacity);
}

void MikuPan_RmlModeSelectShowGallery(float opacity)
{
    if (!g_mode_select.initialized)
    {
        return;
    }
    if (g_mode_select.gallery_opacity != opacity)
    {
        g_mode_select.gallery_opacity = opacity;
        SetOpacity(g_mode_select.gallery_menu, opacity);
    }
    SyncGallery();
}

int MikuPan_RmlModeSelectShowBattleCostume(int costume_number, float opacity)
{
    Rml::Element* label = g_mode_select.battle_costume;
    if (!g_mode_select.initialized || label == nullptr)
        return 0;

    RequestVisible();
    if (g_mode_select.active_panel != 3)
    {
        SetPanelHidden(g_mode_select.main_panel, true);
        SetPanelHidden(g_mode_select.story_panel, true);
        SetHidden(g_mode_select.gallery_panel, true);
        SetHidden(g_mode_select.message_box, true);
        SetHidden(label, false);
        g_mode_select.active_panel = 3;
    }
    if (g_mode_select.battle_costume_number != costume_number)
    {
        char text[96];
        if (costume_number == 0)
            label->SetInnerRML(MikuPan_Translate("Normal"));
        else
        {
            std::snprintf(text, sizeof(text), MikuPan_Translate("Special Costume %d"), costume_number);
            label->SetInnerRML(text);
        }
        g_mode_select.battle_costume_number = costume_number;
    }
    if (g_mode_select.battle_opacity != opacity)
    {
        SetOpacity(label, opacity);
        g_mode_select.battle_opacity = opacity;
    }
    return 1;
}

void MikuPan_RmlModeSelectGalleryBack(void)
{
    if (!g_mode_select.initialized)
    {
        return;
    }
    if (g_mode_select.gallery_viewing_picture)
    {
        g_mode_select.gallery_viewing_picture = false;
        return;
    }
    g_mode_select.gallery_return_requested = true;
}

int MikuPan_RmlModeSelectConsumeGalleryReturn(void)
{
    const bool requested = g_mode_select.gallery_return_requested;
    g_mode_select.gallery_return_requested = false;
    return requested ? 1 : 0;
}

void MikuPan_RmlModeSelectGalleryNavigate(int direction)
{
    if (!g_mode_select.initialized || g_mode_select.gallery_viewing_picture || direction == 0)
    {
        return;
    }
    const int selection = g_mode_select.gallery_selection;
    if (direction == -1 || direction == 1)
    {
        const int column = selection % GalleryColumns;
        const int next_column = (column + direction + GalleryColumns) % GalleryColumns;
        g_mode_select.gallery_selection = selection - column + next_column;
    }
    else
    {
        g_mode_select.gallery_selection =
            (selection + direction % GalleryImageCount + GalleryImageCount) % GalleryImageCount;
    }
}

void MikuPan_RmlModeSelectGalleryConfirm(void)
{
    if (g_mode_select.initialized && !g_mode_select.gallery_viewing_picture)
    {
        g_mode_select.gallery_viewing_picture = true;
    }
}

int MikuPan_RmlModeSelectConsumeSelection(void)
{
    const int selection = g_mode_select.queued_selection;
    g_mode_select.queued_selection = -1;
    return selection;
}

int MikuPan_RmlModeSelectConsumeCommand(void)
{
    const int command = g_mode_select.queued_command;
    g_mode_select.queued_command = MIKUPAN_RML_MODE_SELECT_COMMAND_NONE;
    return command;
}

void MikuPan_RmlModeSelectApplyLanguage(int language)
{
    g_mode_select.story_costume_number = -1;
    g_mode_select.battle_costume_number = -1;
    if (!g_mode_select.initialized)
    {
        return;
    }

    (void)language;

    static const char* const kFilmTitles[2] = {
        "MODE SELECT", "STORY MODE",
    };
    if (g_mode_select.main_panel != nullptr)
    {
        if (Rml::Element* title = g_mode_select.main_panel->QuerySelector(".mode-select-film-title"))
        {
            title->SetInnerRML(MikuPan_Translate(kFilmTitles[0]));
        }
    }
    if (g_mode_select.story_panel != nullptr)
    {
        if (Rml::Element* title = g_mode_select.story_panel->QuerySelector(".mode-select-film-title"))
        {
            title->SetInnerRML(MikuPan_Translate(kFilmTitles[1]));
        }
    }
    if (g_mode_select.gallery_header != nullptr)
    {
        g_mode_select.gallery_header->SetInnerRML(MikuPan_Translate("Gallery"));
    }

    static const char* const kMainLabels[6] = {
        "Story Mode", "Battle Mode", "Option", "Sound Test", "Gallery", "Exit to Title",
    };
    for (int i = 0; i < 6; i++)
    {
        Rml::Element* button = g_mode_select.main_buttons[i];
        Rml::Element* label = button != nullptr ? button->QuerySelector(".mode-select-main-label") : nullptr;
        if (label != nullptr)
        {
            label->SetInnerRML(MikuPan_Translate(kMainLabels[i]));
        }
    }

    static const char* const kStoryRowLabels[5] = {
        "Chapter", "Difficulty", "Costume", "Game Start", "Exit",
    };
    static const char* const kStoryRowSelectors[5] = {
        ".mode-select-story-label",
        ".mode-select-story-label",
        ".mode-select-story-label",
        ".mode-select-story-action",
        ".mode-select-story-action",
    };
    for (int i = 0; i < 5; i++)
    {
        Rml::Element* row = g_mode_select.story_rows[i];
        Rml::Element* label = row != nullptr ? row->QuerySelector(kStoryRowSelectors[i]) : nullptr;
        if (label != nullptr)
        {
            label->SetInnerRML(MikuPan_Translate(kStoryRowLabels[i]));
        }
    }

    static const char* const kChapterValues[6] = {
        "Continue", "Prologue", "Night 1", "Night 2", "Night 3", "Final Night",
    };
    static const char* const kDifficultyValues[3] = {
        "Normal", "Nightmare", "FATAL",
    };
    static const char* const kCostumeValues[4] = {
        "Normal", "Special 1", "Special 2", "Special 3",
    };
    for (int value = 0; value < 6; value++)
    {
        if (Rml::Element* element = g_mode_select.story_value_options[0][value])
        {
            element->SetInnerRML(MikuPan_Translate(kChapterValues[value]));
        }
    }
    for (int value = 0; value < story_value_capacity[1]; value++)
    {
        if (Rml::Element* element = g_mode_select.story_value_options[1][value])
        {
            element->SetInnerRML(MikuPan_Translate(kDifficultyValues[value]));
        }
    }
    for (int value = 0; value < 4; value++)
    {
        if (Rml::Element* element = g_mode_select.story_value_options[2][value])
        {
            element->SetInnerRML(MikuPan_Translate(kCostumeValues[value]));
        }
    }

    static const char* const kMainMessages[6] = {
        "Regular game mode. Start from the chapter of your choice.",
        "Battle against ghosts in a series of missions.",
        "Change the game settings.",
        "Listen to music and sound effects.",
        "Browse various images.",
        "Return to the title screen.",
    };
    static const char* const kStoryMessages[5] = {
        "Choose the chapter to start from.",
        "Choose the game difficulty.",
        "Choose Miku's costume.",
        "Start the game with these settings.",
        "Return to Mode Select.",
    };
    for (int i = 0; i < 6; i++)
    {
        if (g_mode_select.main_messages[i] != nullptr)
        {
            g_mode_select.main_messages[i]->SetInnerRML(MikuPan_Translate(kMainMessages[i]));
        }
    }
    for (int i = 0; i < 5; i++)
    {
        if (g_mode_select.story_messages[i] != nullptr)
        {
            g_mode_select.story_messages[i]->SetInnerRML(MikuPan_Translate(kStoryMessages[i]));
        }
    }
    UpdateGalleryMenuText(g_mode_select.main_gallery_unlocked == 1,
                          g_mode_select.main_gallery_assets_ready == 1);
    UpdateStoryDifficultyMessage();

}

}
