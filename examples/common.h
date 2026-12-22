/* common.h -- Small helpers shared by the r3d examples. */

#ifndef R3D_EXAMPLES_COMMON_H
#define R3D_EXAMPLES_COMMON_H

#include <raylib.h>
#include <raymath.h>
#include <stdbool.h>

#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

#ifndef RESOURCES_PATH
#   define RESOURCES_PATH "./"
#endif

// ========================================
// SETTINGS PANEL
// ========================================

#define UI_WIDTH        290
#define UI_ROW          20
#define UI_MARGIN       10
#define UI_LABEL_WIDTH  110

static struct {
    Rectangle bounds;
    float y;
    float height;
    int capture;
    bool styled;
} ui_;

enum { UI_CAPTURE_NONE, UI_CAPTURE_PANEL, UI_CAPTURE_SCENE };

static bool UI_IsMouseOver(void)
{
    return CheckCollisionPointRec(GetMousePosition(), ui_.bounds);
}

static int UI_UpdateCapture(void)
{
    bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT) || IsMouseButtonDown(MOUSE_BUTTON_RIGHT) || IsMouseButtonDown(MOUSE_BUTTON_MIDDLE);

    if (!down) ui_.capture = UI_CAPTURE_NONE;
    else if (ui_.capture == UI_CAPTURE_NONE) ui_.capture = UI_IsMouseOver() ? UI_CAPTURE_PANEL : UI_CAPTURE_SCENE;

    return ui_.capture;
}

static bool UI_SceneHasMouse(void)
{
    int capture = UI_UpdateCapture();
    return (capture == UI_CAPTURE_SCENE) || (capture == UI_CAPTURE_NONE && !UI_IsMouseOver());
}

static void UI_SetupStyle(void)
{
    GuiSetStyle(DEFAULT, BORDER_COLOR_NORMAL, 0x5a5f6aff);
    GuiSetStyle(DEFAULT, BASE_COLOR_NORMAL, 0x2a2d34ff);
    GuiSetStyle(DEFAULT, TEXT_COLOR_NORMAL, 0xd0d4dcff);
    GuiSetStyle(DEFAULT, BORDER_COLOR_FOCUSED, 0x8ab4f8ff);
    GuiSetStyle(DEFAULT, BASE_COLOR_FOCUSED, 0x343844ff);
    GuiSetStyle(DEFAULT, TEXT_COLOR_FOCUSED, 0xffffffff);
    GuiSetStyle(DEFAULT, BORDER_COLOR_PRESSED, 0x8ab4f8ff);
    GuiSetStyle(DEFAULT, BASE_COLOR_PRESSED, 0x4a6fa5ff);
    GuiSetStyle(DEFAULT, TEXT_COLOR_PRESSED, 0xffffffff);
    GuiSetStyle(DEFAULT, BORDER_COLOR_DISABLED, 0x3a3d44ff);
    GuiSetStyle(DEFAULT, BASE_COLOR_DISABLED, 0x24262bff);
    GuiSetStyle(DEFAULT, TEXT_COLOR_DISABLED, 0x6a6e78ff);
    GuiSetStyle(DEFAULT, LINE_COLOR, 0x8ab4f8ff);
    GuiSetStyle(DEFAULT, BACKGROUND_COLOR, 0x1e2026ff);
    ui_.styled = true;
}

static Rectangle UI_NextRow(float height)
{
    Rectangle row = {ui_.bounds.x + UI_MARGIN, ui_.y, ui_.bounds.width - 2 * UI_MARGIN, height};
    ui_.y += height + 4;
    return row;
}

static void UI_Begin(const char* title)
{
    if (!ui_.styled) UI_SetupStyle();

    ui_.bounds = (Rectangle) {10, 10, UI_WIDTH, ui_.height};
    if (ui_.height > 0) DrawRectangleRounded(ui_.bounds, 0.03f, 8, Fade((Color) {20, 22, 28, 255}, 0.85f));

    ui_.y = ui_.bounds.y + UI_MARGIN;
    if (title) GuiLabel(UI_NextRow(UI_ROW), title);

    if (UI_UpdateCapture() == UI_CAPTURE_SCENE) GuiLock();
}

static void UI_End(void)
{
    GuiLabel(UI_NextRow(UI_ROW), TextFormat("%d FPS - %.2f ms", GetFPS(), 1000.0f * GetFrameTime()));
    ui_.height = ui_.y - ui_.bounds.y + UI_MARGIN - 4;
    GuiUnlock();
}

static void UI_Section(const char* title)
{
    ui_.y += 4;
    GuiLine(UI_NextRow(UI_ROW), title);
}

static void UI_Text(const char* text)
{
    GuiLabel(UI_NextRow(UI_ROW), text);
}

static bool UI_Toggle(const char* label, bool* value)
{
    bool before = *value;
    Rectangle row = UI_NextRow(UI_ROW);
    GuiCheckBox((Rectangle) {row.x, row.y + 3, 14, 14}, label, value);
    return *value != before;
}

static void UI_SliderRow(const char* label, const char* text, float* value, float min, float max)
{
    Rectangle row = UI_NextRow(UI_ROW);
    GuiLabel((Rectangle) {row.x, row.y, UI_LABEL_WIDTH, row.height}, label);
    Rectangle bar = {row.x + UI_LABEL_WIDTH, row.y + 3, row.width - UI_LABEL_WIDTH - 45, row.height - 6};
    GuiSlider(bar, NULL, text, value, min, max);
}

static bool UI_Slider(const char* label, float* value, float min, float max)
{
    float before = *value;
    UI_SliderRow(label, TextFormat("%.2f", *value), value, min, max);
    return *value != before;
}

static bool UI_SliderInt(const char* label, int* value, int min, int max)
{
    int before = *value;
    float f = (float)*value;
    UI_SliderRow(label, TextFormat("%d", *value), &f, (float)min, (float)max);
    *value = (int)(f + 0.5f);
    return *value != before;
}

static bool UI_Combo(const char* label, int* active, const char* items)
{
    int before = *active;
    Rectangle row = UI_NextRow(UI_ROW);
    GuiLabel((Rectangle) {row.x, row.y, UI_LABEL_WIDTH, row.height}, label);
    GuiComboBox((Rectangle) {row.x + UI_LABEL_WIDTH, row.y, row.width - UI_LABEL_WIDTH, row.height}, items, active);
    return *active != before;
}

static void UI_Hint(const char* text)
{
    int width = MeasureText(text, 20);
    int x = (GetScreenWidth() - width) / 2;
    int y = GetScreenHeight() - 34;
    DrawRectangle(x - 10, y - 5, width + 20, 30, Fade(BLACK, 0.5f));
    DrawText(text, x, y, 20, RAYWHITE);
}

// ========================================
// ORBIT CAMERA
// ========================================

typedef struct {
    Vector3 target;
    float distance;
    float yaw;          // Degrees around the vertical axis
    float pitch;        // Degrees above the horizon
    float autoSpeed;    // Degrees per second when idle
    float maxDistance;  // Zoom limit, 0 for the default
} OrbitCamera;

static Camera3D OrbitCamera_Update(OrbitCamera* orbit)
{
    bool sceneMouse = UI_SceneHasMouse();
    bool dragging = IsMouseButtonDown(MOUSE_BUTTON_LEFT) && sceneMouse;

    if (dragging)
    {
        Vector2 delta = GetMouseDelta();
        orbit->yaw -= delta.x * 0.3f;
        orbit->pitch = Clamp(orbit->pitch + delta.y * 0.3f, -10.0f, 85.0f);
    }
    else
    {
        orbit->yaw += orbit->autoSpeed * GetFrameTime();
    }

    if (sceneMouse)
    {
        float maxDistance = (orbit->maxDistance > 0.0f) ? orbit->maxDistance : 500.0f;
        orbit->distance = Clamp(orbit->distance * (1.0f - 0.1f * GetMouseWheelMove()), 0.5f, maxDistance);
    }

    float yaw = orbit->yaw * DEG2RAD;
    float pitch = orbit->pitch * DEG2RAD;

    Vector3 offset = {
        orbit->distance * cosf(pitch) * sinf(yaw),
        orbit->distance * sinf(pitch),
        orbit->distance * cosf(pitch) * cosf(yaw)
    };

    return (Camera3D) {
        .position = Vector3Add(orbit->target, offset),
        .target = orbit->target,
        .up = {0, 1, 0},
        .fovy = 60.0f,
        .projection = CAMERA_PERSPECTIVE
    };
}

// ========================================
// FLY CAMERA
// ========================================

static void FlyCamera_Update(Camera3D* camera, float speed)
{
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) && UI_SceneHasMouse()) DisableCursor();
    if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT)) EnableCursor();

    if (!IsCursorHidden()) return;

    float step = speed * GetFrameTime() * (IsKeyDown(KEY_LEFT_CONTROL) ? 3.0f : 1.0f);
    Vector2 look = Vector2Scale(GetMouseDelta(), 0.1f);

    Vector3 movement = {
        (IsKeyDown(KEY_W) - IsKeyDown(KEY_S)) * step,
        (IsKeyDown(KEY_D) - IsKeyDown(KEY_A)) * step,
        (IsKeyDown(KEY_SPACE) - IsKeyDown(KEY_LEFT_SHIFT)) * step
    };

    UpdateCameraPro(camera, movement, (Vector3) {look.x, look.y, 0}, 0);
}

#endif // R3D_EXAMPLES_COMMON_H
