/**************************************************************************/
/*  nanite_instance_3d.cpp                                                */
/**************************************************************************/

#include "nanite_instance_3d.h"

#include "core/config/engine.h"
#include "core/io/dir_access.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/string/print_string.h"

#include "nanite_builder.h"
#include "scene/3d/camera_3d.h"
#include "scene/main/viewport.h"
#include "servers/rendering/rendering_server.h"

#include <string.h>

static const char *NANITE_CLUSTER_SHADER = R"(
// Nanite-style cluster rendering via GPU vertex pulling, with triplanar PBR.
// Each MultiMesh instance is one visible cluster; INSTANCE_CUSTOM carries
// (cluster_row, tri_count, lod_level, 0). Vertices beyond the cluster's
// triangle count collapse to a degenerate point.
// Cluster geometry has no UVs, so PBR maps are sampled with world-space
// triplanar projection (normal maps via the "whiteout" blend), which also
// stays seam-free across LOD changes.
shader_type spatial;
render_mode cull_disabled;

uniform sampler2D cluster_tex : filter_nearest, repeat_disable, hint_default_black;
uniform vec4 base_color : source_color = vec4(0.80, 0.78, 0.75, 1.0);
uniform float roughness_val : hint_range(0.0, 1.0) = 0.85;
uniform float metallic_val : hint_range(0.0, 1.0) = 0.0;
uniform int debug_mode = 0; // 0 shaded, 1 LOD colors, 2 cluster colors

uniform sampler2D albedo_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable, hint_default_white;
uniform sampler2D normal_tex : filter_linear_mipmap_anisotropic, repeat_enable, hint_normal;
uniform sampler2D roughness_tex : filter_linear_mipmap_anisotropic, repeat_enable, hint_default_white;
uniform sampler2D ao_tex : filter_linear_mipmap_anisotropic, repeat_enable, hint_default_white;
uniform bool use_normal_map = false;
uniform float uv_scale = 0.25; // texture tiles per world meter
uniform float normal_strength : hint_range(0.0, 2.0) = 1.0;
uniform float triplanar_sharpness : hint_range(1.0, 16.0) = 4.0;
uniform float ao_strength : hint_range(0.0, 1.0) = 1.0;

varying flat vec3 v_debug_color;
varying vec3 v_world_pos;
varying vec3 v_world_nrm;

vec3 hash_color(float n) {
	return 0.55 + 0.45 * cos(6.28318 * (n * vec3(1.0) + vec3(0.0, 0.33, 0.67)));
}

void vertex() {
	int row = int(INSTANCE_CUSTOM.x + 0.5);
	int vert_count = int(INSTANCE_CUSTOM.y + 0.5) * 3;

	if (VERTEX_ID >= vert_count) {
		VERTEX = vec3(0.0);
		NORMAL = vec3(0.0, 1.0, 0.0);
		v_debug_color = vec3(0.0);
	} else {
		vec4 t0 = texelFetch(cluster_tex, ivec2(VERTEX_ID * 2, row), 0);
		vec4 t1 = texelFetch(cluster_tex, ivec2(VERTEX_ID * 2 + 1, row), 0);
		VERTEX = t0.xyz;
		NORMAL = normalize(t1.xyz);
		if (debug_mode == 1) {
			v_debug_color = hash_color(t0.w * 0.6180339887);
		} else if (debug_mode == 2) {
			v_debug_color = hash_color(float(row) * 0.6180339887);
		} else {
			v_debug_color = base_color.rgb;
		}
	}
	v_world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	v_world_nrm = MODEL_NORMAL_MATRIX * NORMAL;
}

void fragment() {
	if (debug_mode != 0) {
		ALBEDO = v_debug_color;
		ROUGHNESS = 0.9;
		METALLIC = 0.0;
	} else {
		vec3 wn = normalize(v_world_nrm);
		vec3 w = pow(abs(wn), vec3(triplanar_sharpness));
		w /= (w.x + w.y + w.z);
		vec2 uvx = v_world_pos.zy * uv_scale;
		vec2 uvy = v_world_pos.xz * uv_scale;
		vec2 uvz = v_world_pos.xy * uv_scale;

		vec3 albedo = texture(albedo_tex, uvx).rgb * w.x
				+ texture(albedo_tex, uvy).rgb * w.y
				+ texture(albedo_tex, uvz).rgb * w.z;
		float rough = texture(roughness_tex, uvx).r * w.x
				+ texture(roughness_tex, uvy).r * w.y
				+ texture(roughness_tex, uvz).r * w.z;
		float ao = texture(ao_tex, uvx).r * w.x
				+ texture(ao_tex, uvy).r * w.y
				+ texture(ao_tex, uvz).r * w.z;

		ALBEDO = albedo * base_color.rgb;
		ROUGHNESS = rough * roughness_val;
		METALLIC = metallic_val;
		AO = mix(1.0, ao, ao_strength);

		if (use_normal_map) {
			// Ben Golus's "whiteout" triplanar normal blend.
			vec3 tnx = texture(normal_tex, uvx).xyz * 2.0 - 1.0;
			vec3 tny = texture(normal_tex, uvy).xyz * 2.0 - 1.0;
			vec3 tnz = texture(normal_tex, uvz).xyz * 2.0 - 1.0;
			tnx.xy *= normal_strength;
			tny.xy *= normal_strength;
			tnz.xy *= normal_strength;
			tnx = vec3(tnx.xy + wn.zy, abs(tnx.z) * wn.x);
			tny = vec3(tny.xy + wn.xz, abs(tny.z) * wn.y);
			tnz = vec3(tnz.xy + wn.xy, abs(tnz.z) * wn.z);
			vec3 wnormal = normalize(tnx.zyx * w.x + tny.xzy * w.y + tnz.xyz * w.z);
			NORMAL = normalize((VIEW_MATRIX * vec4(wnormal, 0.0)).xyz);
		}
	}
}
)";

Ref<Shader> NaniteInstance3D::shared_shader;

Ref<Shader> NaniteInstance3D::_get_shared_shader() {
	if (shared_shader.is_null()) {
		shared_shader.instantiate();
		shared_shader->set_code(NANITE_CLUSTER_SHADER);
	}
	return shared_shader;
}

void NaniteInstance3D::free_shared_resources() {
	shared_shader.unref();
}

NaniteInstance3D::NaniteInstance3D() {
	RenderingServer *rs = RenderingServer::get_singleton();
	multimesh = rs->multimesh_create();
	dummy_mesh = rs->mesh_create();
	rs->multimesh_set_mesh(multimesh, dummy_mesh);
	set_base(multimesh);

	material.instantiate();
	material->set_shader(_get_shared_shader());

	// The cluster geometry only exists in the vertex shader, so voxelizing it
	// for SDFGI/VoxelGI is wasted work (and re-voxelizes on every cascade
	// move). Probe GI is still received. Users can override the property.
	set_gi_mode(GI_MODE_DISABLED);

	set_notify_transform(true);
	set_process_internal(true);
}

NaniteInstance3D::~NaniteInstance3D() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs) {
		set_base(RID());
		rs->free_rid(multimesh);
		rs->free_rid(dummy_mesh);
	}
}

void NaniteInstance3D::set_nanite_mesh(const Ref<NaniteMesh> &p_mesh) {
	nanite_mesh = p_mesh;
	_rebuild();
}

void NaniteInstance3D::set_source_mesh(const Ref<Mesh> &p_mesh) {
	source_mesh = p_mesh;
	if (source_mesh.is_null()) {
		return;
	}
	// Scene load: the stored NaniteMesh was already baked from this source
	// (nanite_mesh is serialized before source_mesh), so don't rebake.
	if (nanite_mesh.is_valid() && !nanite_mesh->get_source_mesh_path().is_empty() &&
			nanite_mesh->get_source_mesh_path() == source_mesh->get_path()) {
		return;
	}
	rebake_from_source(true);
}

void NaniteInstance3D::rebake_from_source(bool p_save_resource) {
	ERR_FAIL_COND_MSG(source_mesh.is_null(), "NaniteInstance3D: no source_mesh assigned to bake from.");
	Ref<NaniteMesh> nm = NaniteBuilder::build_from_mesh(source_mesh, 0, false);
	ERR_FAIL_COND_MSG(nm.is_null() || nm->get_cluster_count() == 0, "NaniteInstance3D: bake failed.");

	if (p_save_resource && Engine::get_singleton()->is_editor_hint()) {
		// Save next to the source mesh file, or under res://generated/ for
		// built-in/embedded meshes, so the scene references a small external
		// resource instead of embedding the (large) cluster data.
		String path;
		const String src_path = source_mesh->get_path();
		if (src_path.begins_with("res://") && !src_path.contains("::")) {
			path = src_path.get_basename() + ".nanite.res";
		} else {
			if (!DirAccess::dir_exists_absolute("res://generated")) {
				DirAccess::make_dir_recursive_absolute("res://generated");
			}
			path = String("res://generated/") + String(get_name()).to_snake_case() + ".nanite.res";
		}
		Error err = ResourceSaver::save(nm, path);
		if (err == OK) {
			nm->set_path(path, true);
			print_line(vformat("[Nanite] baked %s (%d clusters, %d levels, %d tris)",
					path, nm->get_cluster_count(), nm->get_level_count(), nm->get_leaf_tri_count()));
		} else {
			WARN_PRINT(vformat("NaniteInstance3D: baked in memory but couldn't save '%s' (error %d).", path, err));
		}
	}
	set_nanite_mesh(nm);
}

void NaniteInstance3D::set_pixel_error(float p_error) {
	pixel_error = CLAMP(p_error, 0.05f, 256.0f);
	selection_dirty = true;
}

void NaniteInstance3D::set_base_color(const Color &p_color) {
	base_color = p_color;
	if (material.is_valid()) {
		material->set_shader_parameter("base_color", base_color);
	}
}

void NaniteInstance3D::set_debug_mode(DebugMode p_mode) {
	debug_mode = p_mode;
	if (material.is_valid()) {
		material->set_shader_parameter("debug_mode", (int)debug_mode);
	}
}

void NaniteInstance3D::_apply_material_parameters() {
	if (material.is_null()) {
		return;
	}
	material->set_shader_parameter("base_color", base_color);
	material->set_shader_parameter("debug_mode", (int)debug_mode);
	material->set_shader_parameter("albedo_tex", albedo_texture);
	material->set_shader_parameter("normal_tex", normal_texture);
	material->set_shader_parameter("roughness_tex", roughness_texture);
	material->set_shader_parameter("ao_tex", ao_texture);
	material->set_shader_parameter("use_normal_map", normal_texture.is_valid());
	material->set_shader_parameter("roughness_val", roughness);
	material->set_shader_parameter("metallic_val", metallic);
	material->set_shader_parameter("uv_scale", uv_scale);
	material->set_shader_parameter("normal_strength", normal_strength);
	material->set_shader_parameter("triplanar_sharpness", triplanar_sharpness);
	material->set_shader_parameter("ao_strength", ao_strength);
}

void NaniteInstance3D::set_albedo_texture(const Ref<Texture2D> &p_tex) {
	albedo_texture = p_tex;
	_apply_material_parameters();
}

void NaniteInstance3D::set_normal_texture(const Ref<Texture2D> &p_tex) {
	normal_texture = p_tex;
	_apply_material_parameters();
}

void NaniteInstance3D::set_roughness_texture(const Ref<Texture2D> &p_tex) {
	roughness_texture = p_tex;
	_apply_material_parameters();
}

void NaniteInstance3D::set_ao_texture(const Ref<Texture2D> &p_tex) {
	ao_texture = p_tex;
	_apply_material_parameters();
}

void NaniteInstance3D::set_roughness(float p_value) {
	roughness = p_value;
	_apply_material_parameters();
}

void NaniteInstance3D::set_metallic(float p_value) {
	metallic = p_value;
	_apply_material_parameters();
}

void NaniteInstance3D::set_uv_scale(float p_value) {
	uv_scale = MAX(p_value, 0.0001f);
	_apply_material_parameters();
}

void NaniteInstance3D::set_normal_strength(float p_value) {
	normal_strength = p_value;
	_apply_material_parameters();
}

void NaniteInstance3D::set_triplanar_sharpness(float p_value) {
	triplanar_sharpness = CLAMP(p_value, 1.0f, 16.0f);
	_apply_material_parameters();
}

void NaniteInstance3D::set_ao_strength(float p_value) {
	ao_strength = CLAMP(p_value, 0.0f, 1.0f);
	_apply_material_parameters();
}

AABB NaniteInstance3D::get_aabb() const {
	if (nanite_mesh.is_null()) {
		return AABB();
	}
	AABB aabb = nanite_mesh->get_source_aabb();
	return aabb.grow(MAX(aabb.get_longest_axis_size() * 0.05, 0.1));
}

void NaniteInstance3D::_rebuild() {
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->mesh_clear(dummy_mesh);
	prev_selection.clear();
	selection_dirty = true;
	stat_visible_clusters = 0;
	stat_visible_tris = 0;

	if (nanite_mesh.is_null() || nanite_mesh->get_cluster_count() == 0) {
		rs->multimesh_allocate_data(multimesh, 0, RSE::MULTIMESH_TRANSFORM_3D, false, true);
		capacity = 0;
		update_gizmos();
		return;
	}

	// dummy mesh: 384 vertices = 128 triangles; the shader overrides everything
	{
		PackedVector3Array verts;
		verts.resize(NaniteMesh::VERTS_PER_CLUSTER);
		Array arrays;
		arrays.resize(RSE::ARRAY_MAX);
		arrays[RSE::ARRAY_VERTEX] = verts;
		rs->mesh_add_surface_from_arrays(dummy_mesh, RSE::PRIMITIVE_TRIANGLES, arrays);
		rs->mesh_surface_set_material(dummy_mesh, 0, material->get_rid());
	}

	capacity = MAX(nanite_mesh->get_leaf_cluster_count(), 1);
	rs->multimesh_allocate_data(multimesh, capacity, RSE::MULTIMESH_TRANSFORM_3D, false, true);

	buffer.resize(capacity * FLOATS_PER_INSTANCE);
	float *w = buffer.ptrw();
	memset(w, 0, (size_t)buffer.size() * sizeof(float));
	for (int i = 0; i < capacity; i++) {
		int o = i * FLOATS_PER_INSTANCE;
		w[o + 0] = 1.0f; // identity transform rows
		w[o + 5] = 1.0f;
		w[o + 10] = 1.0f;
	}
	rs->multimesh_set_buffer(multimesh, buffer);
	rs->multimesh_set_visible_instances(multimesh, 0);

	material->set_shader_parameter("cluster_tex", nanite_mesh->get_data_texture());
	_apply_material_parameters();

	set_custom_aabb(get_aabb());
	update_gizmos();
}

void NaniteInstance3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_INTERNAL_PROCESS: {
			_update_selection();
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			selection_dirty = true;
		} break;
	}
}

void NaniteInstance3D::_update_selection() {
	if (frozen || capacity == 0 || !is_inside_tree() || nanite_mesh.is_null()) {
		return;
	}
	// Staggered updates: with many instances, spreading re-selection over
	// update_interval frames keeps the per-frame CPU cost flat.
	if (update_interval > 1) {
		uint64_t frame = Engine::get_singleton()->get_process_frames();
		if ((frame + (uint64_t)get_instance_id()) % (uint64_t)update_interval != 0) {
			return;
		}
	}
	Viewport *vp = get_viewport();
	if (vp == nullptr) {
		return;
	}
	Camera3D *cam = vp->get_camera_3d();

	if (cam == nullptr) {
		// no camera (e.g. bare headless scene): show the DAG roots
		if (!selection_dirty) {
			return;
		}
		selection_dirty = false;
		Vector<int32_t> roots;
		const float *parent_err = nanite_mesh->get_parent_error().ptr();
		for (int i = 0; i < nanite_mesh->get_cluster_count(); i++) {
			if (parent_err[i] >= NaniteMesh::INF_ERROR) {
				roots.push_back(i);
			}
		}
		_upload_selection(roots);
		return;
	}

	Transform3D xform = get_global_transform();
	Transform3D cam_xform = cam->get_global_transform();
	if (!selection_dirty && cam_xform.is_equal_approx(prev_cam_transform) &&
			xform.is_equal_approx(prev_transform) && Math::is_equal_approx(pixel_error, prev_tau)) {
		return;
	}
	prev_cam_transform = cam_xform;
	prev_transform = xform;
	prev_tau = pixel_error;
	selection_dirty = false;

	uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	Vector<int32_t> selection;
	_select_clusters(cam, xform, selection);
	stat_select_ms = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;

	if (selection == prev_selection) {
		return;
	}
	prev_selection = selection;
	_upload_selection(selection);
}

void NaniteInstance3D::_select_clusters(Camera3D *p_camera, const Transform3D &p_xform,
		Vector<int32_t> &r_selection) const {
	const int count = nanite_mesh->get_cluster_count();
	const float *self_err = nanite_mesh->get_self_error().ptr();
	const float *parent_err = nanite_mesh->get_parent_error().ptr();
	const float *self_sph = nanite_mesh->get_self_sphere().ptr();
	const float *parent_sph = nanite_mesh->get_parent_sphere().ptr();
	const float *bound_sph = nanite_mesh->get_bound_sphere().ptr();

	const float vp_h = get_viewport()->get_visible_rect().size.y;
	const float tau = pixel_error;
	const float znear = p_camera->get_near();
	const Vector3 cam_pos = p_camera->get_global_position();
	const bool ortho = p_camera->get_projection() == Camera3D::PROJECTION_ORTHOGONAL;
	// perspective: world error e at distance d covers e * k / d pixels
	// orthogonal:  e covers e * k_ortho pixels regardless of distance
	const float k = ortho ? (vp_h / MAX(p_camera->get_size(), 1e-4)) : (vp_h * 0.5f / Math::tan(Math::deg_to_rad(p_camera->get_fov()) * 0.5f));

	const Basis &basis = p_xform.basis;
	const float smax = MAX(basis.get_column(0).length(), MAX(basis.get_column(1).length(), basis.get_column(2).length()));

	// frustum planes; probe which sign means "outside" once
	Vector<Plane> planes = p_camera->get_frustum();
	const Plane *planes_ptr = planes.ptr();
	const int plane_count = planes.size();
	float flip = 1.0f;
	{
		Vector3 inside_pt = cam_pos - p_camera->get_global_transform().basis.get_column(2) * (znear + 1.0f);
		if (plane_count > 0 && planes_ptr[0].distance_to(inside_pt) > 0.0f) {
			flip = -1.0f;
		}
	}

	for (int i = 0; i < count; i++) {
		const int s4 = i * 4;

		// parent test: if the parent's version is good enough, skip
		const float pe = parent_err[i];
		if (pe < NaniteMesh::INF_ERROR) {
			float pproj;
			if (ortho) {
				pproj = pe * smax * k;
			} else {
				const Vector3 pc = p_xform.xform(Vector3(parent_sph[s4], parent_sph[s4 + 1], parent_sph[s4 + 2]));
				const float pd = MAX(cam_pos.distance_to(pc) - parent_sph[s4 + 3] * smax, znear);
				pproj = pe * smax * k / pd;
			}
			if (pproj <= tau) {
				continue; // a coarser cluster covers this
			}
		}

		// self test: this cluster must be accurate enough
		const float se = self_err[i];
		if (se > 0.0f) {
			float sproj;
			if (ortho) {
				sproj = se * smax * k;
			} else {
				const Vector3 sc = p_xform.xform(Vector3(self_sph[s4], self_sph[s4 + 1], self_sph[s4 + 2]));
				const float sd = MAX(cam_pos.distance_to(sc) - self_sph[s4 + 3] * smax, znear);
				sproj = se * smax * k / sd;
			}
			if (sproj > tau) {
				continue; // too coarse here; finer children will be drawn
			}
		}

		// frustum cull on the geometric bounding sphere
		const Vector3 bc = p_xform.xform(Vector3(bound_sph[s4], bound_sph[s4 + 1], bound_sph[s4 + 2]));
		const float br = bound_sph[s4 + 3] * smax;
		bool culled = false;
		for (int p = 0; p < plane_count; p++) {
			if (flip * planes_ptr[p].distance_to(bc) > br) {
				culled = true;
				break;
			}
		}
		if (culled) {
			continue;
		}

		r_selection.push_back(i);
	}
}

void NaniteInstance3D::_upload_selection(const Vector<int32_t> &p_selection) {
	RenderingServer *rs = RenderingServer::get_singleton();
	const int32_t *sel = p_selection.ptr();
	const int sel_count = MIN(p_selection.size(), capacity);
	const int32_t *tri_counts = nanite_mesh->get_tri_counts().ptr();
	const int32_t *lod_levels = nanite_mesh->get_lod_levels().ptr();

	float *w = buffer.ptrw();
	int tri_total = 0;
	for (int i = 0; i < sel_count; i++) {
		const int c = sel[i];
		const int o = i * FLOATS_PER_INSTANCE;
		w[o + 12] = (float)c;
		w[o + 13] = (float)tri_counts[c];
		w[o + 14] = (float)lod_levels[c];
		w[o + 15] = 0.0f;
		tri_total += tri_counts[c];
	}
	rs->multimesh_set_buffer(multimesh, buffer);
	rs->multimesh_set_visible_instances(multimesh, sel_count);
	stat_visible_clusters = sel_count;
	stat_visible_tris = tri_total;
}

void NaniteInstance3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_nanite_mesh", "mesh"), &NaniteInstance3D::set_nanite_mesh);
	ClassDB::bind_method(D_METHOD("get_nanite_mesh"), &NaniteInstance3D::get_nanite_mesh);
	ClassDB::bind_method(D_METHOD("set_source_mesh", "mesh"), &NaniteInstance3D::set_source_mesh);
	ClassDB::bind_method(D_METHOD("get_source_mesh"), &NaniteInstance3D::get_source_mesh);
	ClassDB::bind_method(D_METHOD("rebake_from_source", "save_resource"), &NaniteInstance3D::rebake_from_source, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("set_pixel_error", "pixels"), &NaniteInstance3D::set_pixel_error);
	ClassDB::bind_method(D_METHOD("get_pixel_error"), &NaniteInstance3D::get_pixel_error);
	ClassDB::bind_method(D_METHOD("set_base_color", "color"), &NaniteInstance3D::set_base_color);
	ClassDB::bind_method(D_METHOD("get_base_color"), &NaniteInstance3D::get_base_color);
	ClassDB::bind_method(D_METHOD("set_debug_mode", "mode"), &NaniteInstance3D::set_debug_mode);
	ClassDB::bind_method(D_METHOD("get_debug_mode"), &NaniteInstance3D::get_debug_mode);
	ClassDB::bind_method(D_METHOD("set_frozen", "frozen"), &NaniteInstance3D::set_frozen);
	ClassDB::bind_method(D_METHOD("is_frozen"), &NaniteInstance3D::is_frozen);
	ClassDB::bind_method(D_METHOD("set_albedo_texture", "texture"), &NaniteInstance3D::set_albedo_texture);
	ClassDB::bind_method(D_METHOD("get_albedo_texture"), &NaniteInstance3D::get_albedo_texture);
	ClassDB::bind_method(D_METHOD("set_normal_texture", "texture"), &NaniteInstance3D::set_normal_texture);
	ClassDB::bind_method(D_METHOD("get_normal_texture"), &NaniteInstance3D::get_normal_texture);
	ClassDB::bind_method(D_METHOD("set_roughness_texture", "texture"), &NaniteInstance3D::set_roughness_texture);
	ClassDB::bind_method(D_METHOD("get_roughness_texture"), &NaniteInstance3D::get_roughness_texture);
	ClassDB::bind_method(D_METHOD("set_ao_texture", "texture"), &NaniteInstance3D::set_ao_texture);
	ClassDB::bind_method(D_METHOD("get_ao_texture"), &NaniteInstance3D::get_ao_texture);
	ClassDB::bind_method(D_METHOD("set_roughness", "value"), &NaniteInstance3D::set_roughness);
	ClassDB::bind_method(D_METHOD("get_roughness"), &NaniteInstance3D::get_roughness);
	ClassDB::bind_method(D_METHOD("set_metallic", "value"), &NaniteInstance3D::set_metallic);
	ClassDB::bind_method(D_METHOD("get_metallic"), &NaniteInstance3D::get_metallic);
	ClassDB::bind_method(D_METHOD("set_uv_scale", "value"), &NaniteInstance3D::set_uv_scale);
	ClassDB::bind_method(D_METHOD("get_uv_scale"), &NaniteInstance3D::get_uv_scale);
	ClassDB::bind_method(D_METHOD("set_normal_strength", "value"), &NaniteInstance3D::set_normal_strength);
	ClassDB::bind_method(D_METHOD("get_normal_strength"), &NaniteInstance3D::get_normal_strength);
	ClassDB::bind_method(D_METHOD("set_triplanar_sharpness", "value"), &NaniteInstance3D::set_triplanar_sharpness);
	ClassDB::bind_method(D_METHOD("get_triplanar_sharpness"), &NaniteInstance3D::get_triplanar_sharpness);
	ClassDB::bind_method(D_METHOD("set_ao_strength", "value"), &NaniteInstance3D::set_ao_strength);
	ClassDB::bind_method(D_METHOD("get_ao_strength"), &NaniteInstance3D::get_ao_strength);
	ClassDB::bind_method(D_METHOD("set_update_interval", "frames"), &NaniteInstance3D::set_update_interval);
	ClassDB::bind_method(D_METHOD("get_update_interval"), &NaniteInstance3D::get_update_interval);
	ClassDB::bind_method(D_METHOD("get_visible_clusters"), &NaniteInstance3D::get_visible_clusters);
	ClassDB::bind_method(D_METHOD("get_visible_triangles"), &NaniteInstance3D::get_visible_triangles);
	ClassDB::bind_method(D_METHOD("get_select_ms"), &NaniteInstance3D::get_select_ms);

	// NOTE: nanite_mesh must be declared (and thus serialized) BEFORE
	// source_mesh so scene loading doesn't trigger a redundant rebake.
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "nanite_mesh", PROPERTY_HINT_RESOURCE_TYPE, "NaniteMesh"), "set_nanite_mesh", "get_nanite_mesh");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "source_mesh", PROPERTY_HINT_RESOURCE_TYPE, "Mesh"), "set_source_mesh", "get_source_mesh");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pixel_error", PROPERTY_HINT_RANGE, "0.05,16.0,0.05,or_greater"), "set_pixel_error", "get_pixel_error");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "base_color"), "set_base_color", "get_base_color");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "debug_mode", PROPERTY_HINT_ENUM, "Shaded,LOD Levels,Clusters"), "set_debug_mode", "get_debug_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "frozen"), "set_frozen", "is_frozen");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "update_interval", PROPERTY_HINT_RANGE, "1,16,1"), "set_update_interval", "get_update_interval");

	ADD_GROUP("Material", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "albedo_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_albedo_texture", "get_albedo_texture");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "normal_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_normal_texture", "get_normal_texture");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "roughness_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_roughness_texture", "get_roughness_texture");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "ao_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_ao_texture", "get_ao_texture");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "roughness", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_roughness", "get_roughness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "metallic", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_metallic", "get_metallic");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "uv_scale", PROPERTY_HINT_RANGE, "0.01,8.0,0.01,or_greater"), "set_uv_scale", "get_uv_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "normal_strength", PROPERTY_HINT_RANGE, "0.0,2.0,0.01"), "set_normal_strength", "get_normal_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "triplanar_sharpness", PROPERTY_HINT_RANGE, "1.0,16.0,0.1"), "set_triplanar_sharpness", "get_triplanar_sharpness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ao_strength", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_ao_strength", "get_ao_strength");

	BIND_ENUM_CONSTANT(DEBUG_MODE_SHADED);
	BIND_ENUM_CONSTANT(DEBUG_MODE_LOD_LEVELS);
	BIND_ENUM_CONSTANT(DEBUG_MODE_CLUSTERS);
}
