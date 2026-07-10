/**************************************************************************/
/*  nanite_instance_3d.h                                                  */
/**************************************************************************/
/* Runtime renderer for a NaniteMesh.                                     */
/*                                                                        */
/* Every frame (when the camera or the node moved) the flat cluster list  */
/* is walked and the Nanite LOD cut is selected:                          */
/*   draw cluster iff projected(self_error) <= tau                        */
/*                AND projected(parent_error) > tau                       */
/* with the conservative sphere projection                                */
/*   projected_px = err * (viewport_h/2 / tan(fov/2)) / max(dist, znear). */
/* Selected clusters are frustum-culled and written into a MultiMesh      */
/* whose vertex shader pulls cluster geometry from the NaniteMesh data    */
/* texture (VERTEX_ID + INSTANCE_CUSTOM).                                 */
/**************************************************************************/

#pragma once

#include "scene/3d/visual_instance_3d.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

#include "nanite_mesh.h"

class Camera3D;

class NaniteInstance3D : public GeometryInstance3D {
	GDCLASS(NaniteInstance3D, GeometryInstance3D);

public:
	enum DebugMode {
		DEBUG_MODE_SHADED,
		DEBUG_MODE_LOD_LEVELS,
		DEBUG_MODE_CLUSTERS,
	};

private:
	static const int FLOATS_PER_INSTANCE = 16; // 12 transform + 4 custom data

	Ref<NaniteMesh> nanite_mesh;
	Ref<Mesh> source_mesh; // authoring convenience: assigning it auto-bakes nanite_mesh
	float pixel_error = 1.0f;
	Color base_color = Color(0.8, 0.78, 0.75);
	DebugMode debug_mode = DEBUG_MODE_SHADED;
	bool frozen = false;
	int update_interval = 1;

	// Triplanar PBR material (cluster geometry has no UVs).
	Ref<Texture2D> albedo_texture;
	Ref<Texture2D> normal_texture;
	Ref<Texture2D> roughness_texture;
	Ref<Texture2D> ao_texture;
	float roughness = 0.85f;
	float metallic = 0.0f;
	float uv_scale = 0.25f;
	float normal_strength = 1.0f;
	float triplanar_sharpness = 4.0f;
	float ao_strength = 1.0f;

	void _apply_material_parameters();

	RID multimesh;
	RID dummy_mesh;
	Ref<ShaderMaterial> material;

	// One compiled shader (= one pipeline set) shared by every instance.
	static Ref<Shader> shared_shader;
	static Ref<Shader> _get_shared_shader();

	int capacity = 0;
	Vector<float> buffer;
	Vector<int32_t> prev_selection;
	Transform3D prev_cam_transform;
	Transform3D prev_transform;
	float prev_tau = -1.0f;
	bool selection_dirty = true;

	int stat_visible_clusters = 0;
	int stat_visible_tris = 0;
	double stat_select_ms = 0.0;

	void _rebuild();
	void _update_selection();
	void _select_clusters(Camera3D *p_camera, const Transform3D &p_xform, Vector<int32_t> &r_selection) const;
	void _upload_selection(const Vector<int32_t> &p_selection);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_nanite_mesh(const Ref<NaniteMesh> &p_mesh);
	Ref<NaniteMesh> get_nanite_mesh() const { return nanite_mesh; }
	void set_source_mesh(const Ref<Mesh> &p_mesh);
	Ref<Mesh> get_source_mesh() const { return source_mesh; }
	void rebake_from_source(bool p_save_resource = true);
	void set_pixel_error(float p_error);
	float get_pixel_error() const { return pixel_error; }
	void set_base_color(const Color &p_color);
	Color get_base_color() const { return base_color; }
	void set_debug_mode(DebugMode p_mode);
	DebugMode get_debug_mode() const { return debug_mode; }
	void set_frozen(bool p_frozen) { frozen = p_frozen; }
	bool is_frozen() const { return frozen; }

	void set_albedo_texture(const Ref<Texture2D> &p_tex);
	Ref<Texture2D> get_albedo_texture() const { return albedo_texture; }
	void set_normal_texture(const Ref<Texture2D> &p_tex);
	Ref<Texture2D> get_normal_texture() const { return normal_texture; }
	void set_roughness_texture(const Ref<Texture2D> &p_tex);
	Ref<Texture2D> get_roughness_texture() const { return roughness_texture; }
	void set_ao_texture(const Ref<Texture2D> &p_tex);
	Ref<Texture2D> get_ao_texture() const { return ao_texture; }
	void set_roughness(float p_value);
	float get_roughness() const { return roughness; }
	void set_metallic(float p_value);
	float get_metallic() const { return metallic; }
	void set_uv_scale(float p_value);
	float get_uv_scale() const { return uv_scale; }
	void set_normal_strength(float p_value);
	float get_normal_strength() const { return normal_strength; }
	void set_triplanar_sharpness(float p_value);
	float get_triplanar_sharpness() const { return triplanar_sharpness; }
	void set_ao_strength(float p_value);
	float get_ao_strength() const { return ao_strength; }
	void set_update_interval(int p_frames) { update_interval = MAX(p_frames, 1); }
	int get_update_interval() const { return update_interval; }

	int get_visible_clusters() const { return stat_visible_clusters; }
	int get_visible_triangles() const { return stat_visible_tris; }
	double get_select_ms() const { return stat_select_ms; }

	virtual AABB get_aabb() const override;

	static void free_shared_resources(); // called at module uninitialize

	NaniteInstance3D();
	~NaniteInstance3D();
};

VARIANT_ENUM_CAST(NaniteInstance3D::DebugMode);
