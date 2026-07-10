/**************************************************************************/
/*  nanite_mesh.h                                                         */
/**************************************************************************/
/* Nanite-style virtualized geometry module for Godot.                   */
/* Baked cluster LOD DAG resource. See NaniteBuilder for construction.   */
/**************************************************************************/

#pragma once

#include "core/io/resource.h"
#include "scene/resources/image_texture.h"

class NaniteMesh : public Resource {
	GDCLASS(NaniteMesh, Resource);

public:
	// Every cluster holds up to CLUSTER_TRIS triangles, baked as one row of an
	// RGBA32F data texture: per vertex, texel0 = (pos.xyz, lod_level) and
	// texel1 = (normal.xyz, 0).
	static const int CLUSTER_TRIS = 128;
	static const int VERTS_PER_CLUSTER = CLUSTER_TRIS * 3; // 384
	static const int TEX_WIDTH = VERTS_PER_CLUSTER * 2; // 768 texels per row
	static const int FLOATS_PER_CLUSTER = TEX_WIDTH * 4; // 3072 floats per row
	static constexpr float INF_ERROR = 1e30f;

private:
	int cluster_count = 0;
	int leaf_cluster_count = 0;
	int leaf_tri_count = 0;
	int level_count = 0;
	AABB source_aabb;
	String source_mesh_path; // resource path this hierarchy was baked from

	Vector<float> vertex_blob;
	Vector<int32_t> tri_counts;
	Vector<int32_t> lod_levels;
	Vector<float> self_error;
	Vector<float> parent_error;
	Vector<float> self_sphere; // 4 floats per cluster (generating group sphere)
	Vector<float> parent_sphere; // 4 floats per cluster (parent group sphere)
	Vector<float> bound_sphere; // 4 floats per cluster (tight geometric sphere)

	Ref<ImageTexture> data_texture;

protected:
	static void _bind_methods();

public:
	void set_cluster_count(int p_count);
	int get_cluster_count() const { return cluster_count; }
	void set_leaf_cluster_count(int p_count) { leaf_cluster_count = p_count; }
	int get_leaf_cluster_count() const { return leaf_cluster_count; }
	void set_leaf_tri_count(int p_count) { leaf_tri_count = p_count; }
	int get_leaf_tri_count() const { return leaf_tri_count; }
	void set_level_count(int p_count) { level_count = p_count; }
	int get_level_count() const { return level_count; }
	void set_source_aabb(const AABB &p_aabb) { source_aabb = p_aabb; }
	AABB get_source_aabb() const { return source_aabb; }
	void set_source_mesh_path(const String &p_path) { source_mesh_path = p_path; }
	String get_source_mesh_path() const { return source_mesh_path; }

	void set_vertex_blob(const Vector<float> &p_blob);
	Vector<float> get_vertex_blob() const { return vertex_blob; }
	void set_tri_counts(const Vector<int32_t> &p_v) { tri_counts = p_v; }
	Vector<int32_t> get_tri_counts() const { return tri_counts; }
	void set_lod_levels(const Vector<int32_t> &p_v) { lod_levels = p_v; }
	Vector<int32_t> get_lod_levels() const { return lod_levels; }
	void set_self_error(const Vector<float> &p_v) { self_error = p_v; }
	Vector<float> get_self_error() const { return self_error; }
	void set_parent_error(const Vector<float> &p_v) { parent_error = p_v; }
	Vector<float> get_parent_error() const { return parent_error; }
	void set_self_sphere(const Vector<float> &p_v) { self_sphere = p_v; }
	Vector<float> get_self_sphere() const { return self_sphere; }
	void set_parent_sphere(const Vector<float> &p_v) { parent_sphere = p_v; }
	Vector<float> get_parent_sphere() const { return parent_sphere; }
	void set_bound_sphere(const Vector<float> &p_v) { bound_sphere = p_v; }
	Vector<float> get_bound_sphere() const { return bound_sphere; }

	Ref<ImageTexture> get_data_texture();
	int get_total_tri_count() const;

	NaniteMesh() {}
};
