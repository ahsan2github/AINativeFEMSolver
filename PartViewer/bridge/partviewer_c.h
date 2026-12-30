#pragma once
// The part viewer as plain C functions, so that a program built with another compiler (Qt's MinGW) can use it: C++
// classes, exceptions and std::string cannot cross from one compiler to another. Not needed if the GUI uses MSVC.
#ifdef PARTVIEWER_BUILD
#define PV_API __declspec(dllexport)
#else
#define PV_API __declspec(dllimport)
#endif

// Functions that can fail write an error text into 'error' (UTF-8, cut to 'size'); an empty text means success.
extern "C" {
PV_API void* pv_create(char* error, int size);
PV_API void pv_destroy(void* viewer);
PV_API void pv_show(void* viewer, const char* path, char* error, int size);
PV_API void pv_show_mesh(void* viewer, const char* path, char* error, int size);
PV_API void pv_set_mesh_visible(void* viewer, int visible);
PV_API void pv_set_colors(void* viewer, const double* background, const double* edges);
PV_API void pv_render(void* viewer, int width, int height, char* error, int size);
PV_API void pv_start_rotation(void* viewer, int x, int y);
PV_API void pv_rotate(void* viewer, int x, int y);
PV_API void pv_pan(void* viewer, int dx, int dy);
PV_API void pv_zoom(void* viewer, int x, int y, double steps);
PV_API void pv_fit(void* viewer);
PV_API void pv_look_from_corner(void* viewer);
PV_API int pv_hover(void* viewer, int x, int y);
PV_API int pv_clear_hover(void* viewer);
PV_API int pv_pick_face(void* viewer, int x, int y, int* faces, int capacity);
PV_API int pv_selected_faces(void* viewer, int* faces, int capacity);
PV_API void pv_clear_selection(void* viewer);
PV_API int pv_face_count(void* viewer);
}
