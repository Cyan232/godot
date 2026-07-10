/**************************************************************************/
/*  nanite_builder.cpp                                                    */
/**************************************************************************/

#include "nanite_builder.h"

#include "core/os/os.h"
#include "core/string/print_string.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

#include "thirdparty/meshoptimizer/meshoptimizer.h"

#include <float.h>
#include <string.h>
#include <utility>

namespace {

const int GROUP_SIZE = 8;
const float STUCK_RATIO = 0.85f;
const int MAX_LEVELS = 24;

struct BuildCluster {
	LocalVector<uint32_t> indices; // triangle corners, into the shared position pool
	int level = 0;
	float self_err = 0.0f;
	Vector3 self_c;
	float self_r = 0.0f;
	float parent_err = NaniteMesh::INF_ERROR;
	Vector3 parent_c;
	float parent_r = 0.0f;
	Vector3 bound_c;
	float bound_r = 0.0f;
	LocalVector<Vector3> baked_pos; // per corner, filled when the level is finalized
	LocalVector<Vector3> baked_nrm;
};

// Split an index list into clusters of <= NaniteMesh::CLUSTER_TRIS triangles.
void clusterize(const LocalVector<uint32_t> &p_indices, const float *p_positions,
		uint32_t p_vertex_count, LocalVector<LocalVector<uint32_t>> &r_clusters) {
	r_clusters.clear();
	if (p_indices.is_empty()) {
		return;
	}
	const size_t max_vertices = 192;
	const size_t max_triangles = NaniteMesh::CLUSTER_TRIS;
	const size_t min_triangles = (NaniteMesh::CLUSTER_TRIS / 3) & ~3;

	size_t max_meshlets = meshopt_buildMeshletsBound(p_indices.size(), max_vertices, min_triangles);
	LocalVector<meshopt_Meshlet> meshlets;
	meshlets.resize(max_meshlets);
	LocalVector<unsigned int> meshlet_vertices;
	meshlet_vertices.resize(max_meshlets * max_vertices);
	LocalVector<unsigned char> meshlet_triangles;
	meshlet_triangles.resize(max_meshlets * max_triangles * 3);

	size_t count = meshopt_buildMeshletsFlex(meshlets.ptr(), meshlet_vertices.ptr(),
			meshlet_triangles.ptr(), p_indices.ptr(), p_indices.size(),
			p_positions, p_vertex_count, sizeof(float) * 3,
			max_vertices, min_triangles, max_triangles, 0.0f, 2.0f);

	r_clusters.resize(count);
	for (size_t m = 0; m < count; m++) {
		const meshopt_Meshlet &ml = meshlets[m];
		LocalVector<uint32_t> &cluster = r_clusters[m];
		cluster.resize(ml.triangle_count * 3);
		for (unsigned int t = 0; t < ml.triangle_count * 3; t++) {
			cluster[t] = meshlet_vertices[ml.vertex_offset + meshlet_triangles[ml.triangle_offset + t]];
		}
	}
}

// Partition clusters into groups of ~GROUP_SIZE using shared-vertex adjacency.
void group_clusters(const LocalVector<LocalVector<uint32_t>> &p_clusters,
		const float *p_positions, uint32_t p_vertex_count,
		LocalVector<LocalVector<uint32_t>> &r_groups) {
	r_groups.clear();
	uint32_t cluster_count = p_clusters.size();
	if (cluster_count <= (uint32_t)GROUP_SIZE) {
		LocalVector<uint32_t> all;
		for (uint32_t i = 0; i < cluster_count; i++) {
			all.push_back(i);
		}
		r_groups.push_back(std::move(all));
		return;
	}

	LocalVector<unsigned int> concatenated;
	LocalVector<unsigned int> counts;
	counts.resize(cluster_count);
	for (uint32_t c = 0; c < cluster_count; c++) {
		counts[c] = p_clusters[c].size();
		for (uint32_t i = 0; i < p_clusters[c].size(); i++) {
			concatenated.push_back(p_clusters[c][i]);
		}
	}

	LocalVector<unsigned int> destination;
	destination.resize(cluster_count);
	size_t partition_count = meshopt_partitionClusters(destination.ptr(),
			concatenated.ptr(), concatenated.size(), counts.ptr(), cluster_count,
			p_positions, p_vertex_count, sizeof(float) * 3, GROUP_SIZE);

	r_groups.resize(partition_count);
	for (uint32_t c = 0; c < cluster_count; c++) {
		r_groups[destination[c]].push_back(c);
	}
}

// Area-weighted smooth normals. Godot front faces wind clockwise, so the
// cross product operands are swapped to get outward normals.
void compute_normals(const LocalVector<Vector3> &p_positions,
		const LocalVector<uint32_t> &p_indices, LocalVector<Vector3> &r_normals) {
	r_normals.clear();
	r_normals.resize(p_positions.size());
	for (uint32_t i = 0; i < r_normals.size(); i++) {
		r_normals[i] = Vector3();
	}
	for (uint32_t t = 0; t + 2 < p_indices.size(); t += 3) {
		const Vector3 &a = p_positions[p_indices[t]];
		const Vector3 &b = p_positions[p_indices[t + 1]];
		const Vector3 &c = p_positions[p_indices[t + 2]];
		Vector3 n = (c - a).cross(b - a);
		r_normals[p_indices[t]] += n;
		r_normals[p_indices[t + 1]] += n;
		r_normals[p_indices[t + 2]] += n;
	}
	for (uint32_t i = 0; i < r_normals.size(); i++) {
		real_t len = r_normals[i].length();
		r_normals[i] = len > 1e-12 ? r_normals[i] / len : Vector3(0, 1, 0);
	}
}

void finalize_cluster(BuildCluster &p_cluster, const LocalVector<Vector3> &p_positions,
		const LocalVector<Vector3> &p_normals, bool p_leaf) {
	uint32_t corner_count = p_cluster.indices.size();
	p_cluster.baked_pos.resize(corner_count);
	p_cluster.baked_nrm.resize(corner_count);
	Vector3 centroid;
	for (uint32_t i = 0; i < corner_count; i++) {
		const Vector3 &p = p_positions[p_cluster.indices[i]];
		p_cluster.baked_pos[i] = p;
		p_cluster.baked_nrm[i] = p_normals[p_cluster.indices[i]];
		centroid += p;
	}
	centroid /= (real_t)corner_count;
	real_t r2 = 0.0;
	for (uint32_t i = 0; i < corner_count; i++) {
		r2 = MAX(r2, centroid.distance_squared_to(p_cluster.baked_pos[i]));
	}
	p_cluster.bound_c = centroid;
	p_cluster.bound_r = Math::sqrt(r2) + 1e-5f;
	if (p_leaf) {
		p_cluster.self_c = p_cluster.bound_c;
		p_cluster.self_r = p_cluster.bound_r;
	}
}

// Approximate smallest sphere containing all given spheres.
void merge_spheres(const LocalVector<Vector3> &p_centers, const LocalVector<float> &p_radii,
		Vector3 &r_center, float &r_radius) {
	r_center = p_centers[0];
	r_radius = p_radii[0];
	for (uint32_t i = 1; i < p_centers.size(); i++) {
		const Vector3 &sc = p_centers[i];
		float sr = p_radii[i];
		float d = r_center.distance_to(sc);
		if (d + sr <= r_radius) {
			continue;
		}
		if (d + r_radius <= sr) {
			r_center = sc;
			r_radius = sr;
			continue;
		}
		float nr = (d + r_radius + sr) * 0.5f;
		r_center = r_center + (sc - r_center) * ((nr - r_radius) / d);
		r_radius = nr;
	}
	r_radius += 1e-6f;
}

} // namespace

Ref<NaniteMesh> NaniteBuilder::build_from_mesh(const Ref<Mesh> &p_mesh, int p_surface, bool p_verbose) {
	ERR_FAIL_COND_V(p_mesh.is_null(), Ref<NaniteMesh>());
	ERR_FAIL_INDEX_V(p_surface, p_mesh->get_surface_count(), Ref<NaniteMesh>());
	Array arrays = p_mesh->surface_get_arrays(p_surface);
	PackedVector3Array positions = arrays[Mesh::ARRAY_VERTEX];
	PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
	if (indices.is_empty()) {
		indices.resize(positions.size());
		int32_t *w = indices.ptrw();
		for (int i = 0; i < positions.size(); i++) {
			w[i] = i;
		}
	}
	Ref<NaniteMesh> out = build_from_arrays(positions, indices, p_verbose);
	if (out.is_valid()) {
		out->set_source_mesh_path(p_mesh->get_path());
	}
	return out;
}

Ref<NaniteMesh> NaniteBuilder::build_from_arrays(const PackedVector3Array &p_positions,
		const PackedInt32Array &p_indices, bool p_verbose) {
	ERR_FAIL_COND_V(p_positions.is_empty(), Ref<NaniteMesh>());
	ERR_FAIL_COND_V(p_indices.size() < 3, Ref<NaniteMesh>());

	uint64_t t_start = OS::get_singleton()->get_ticks_msec();

	// ------------------------------------------------------------------ weld
	AABB aabb(p_positions[0], Vector3());
	for (int i = 0; i < p_positions.size(); i++) {
		aabb.expand_to(p_positions[i]);
	}
	real_t eps = MAX(aabb.get_longest_axis_size() * 1e-6, 1e-9);

	LocalVector<Vector3> pool; // shared position pool for ALL levels
	{
		HashMap<Vector3i, int> keymap;
		LocalVector<int> remap;
		remap.resize(p_positions.size());
		for (int v = 0; v < p_positions.size(); v++) {
			const Vector3 &p = p_positions[v];
			Vector3i key(Math::round(p.x / eps), Math::round(p.y / eps), Math::round(p.z / eps));
			const int *found = keymap.getptr(key);
			if (found) {
				remap[v] = *found;
			} else {
				int ni = pool.size();
				keymap.insert(key, ni);
				pool.push_back(p);
				remap[v] = ni;
			}
		}
		// build the welded leaf index list, dropping degenerates
		LocalVector<uint32_t> welded;
		for (int t = 0; t + 2 < p_indices.size(); t += 3) {
			int a = remap[p_indices[t]];
			int b = remap[p_indices[t + 1]];
			int c = remap[p_indices[t + 2]];
			if (a == b || b == c || a == c) {
				continue;
			}
			welded.push_back(a);
			welded.push_back(b);
			welded.push_back(c);
		}

		// Positions never change after this point: meshopt simplification only
		// removes triangles / redirects indices to existing vertices, so every
		// LOD level shares this single pool (and locked borders match exactly).
		LocalVector<LocalVector<uint32_t>> leaf_clusters;
		clusterize(welded, (const float *)pool.ptr(), pool.size(), leaf_clusters);

		int leaf_tris = welded.size() / 3;
		if (p_verbose) {
			print_line(vformat("[NaniteBuilder] source: %d tris, %d welded verts", leaf_tris, (int)pool.size()));
		}

		LocalVector<BuildCluster> registry;
		LocalVector<uint32_t> level_members; // registry indices of the current level
		for (uint32_t c = 0; c < leaf_clusters.size(); c++) {
			BuildCluster bc;
			bc.indices = leaf_clusters[c];
			bc.level = 0;
			registry.push_back(bc);
			level_members.push_back(registry.size() - 1);
		}

		const float *pool_f = (const float *)pool.ptr();

		int level = 0;
		while (true) {
			// -------------------------------------------- finalize this level
			LocalVector<uint32_t> level_indices;
			for (uint32_t m = 0; m < level_members.size(); m++) {
				const LocalVector<uint32_t> &ci = registry[level_members[m]].indices;
				for (uint32_t i = 0; i < ci.size(); i++) {
					level_indices.push_back(ci[i]);
				}
			}
			LocalVector<Vector3> normals;
			compute_normals(pool, level_indices, normals);
			for (uint32_t m = 0; m < level_members.size(); m++) {
				finalize_cluster(registry[level_members[m]], pool, normals, level == 0);
			}
			if (p_verbose) {
				print_line(vformat("[NaniteBuilder] level %d: %d clusters, %d tris (%.1fs)",
						level, (int)level_members.size(), (int)(level_indices.size() / 3),
						(OS::get_singleton()->get_ticks_msec() - t_start) / 1000.0));
			}

			if (level_members.size() <= 1 || level >= MAX_LEVELS) {
				break;
			}

			// -------------------------------------------- group clusters
			LocalVector<LocalVector<uint32_t>> cluster_lists;
			cluster_lists.resize(level_members.size());
			for (uint32_t m = 0; m < level_members.size(); m++) {
				cluster_lists[m] = registry[level_members[m]].indices;
			}
			LocalVector<LocalVector<uint32_t>> groups;
			group_clusters(cluster_lists, pool_f, pool.size(), groups);

			// lock vertices belonging to more than one group (group boundaries)
			LocalVector<int32_t> vertex_group;
			vertex_group.resize(pool.size());
			for (uint32_t v = 0; v < vertex_group.size(); v++) {
				vertex_group[v] = -1;
			}
			for (uint32_t g = 0; g < groups.size(); g++) {
				for (uint32_t gc = 0; gc < groups[g].size(); gc++) {
					const LocalVector<uint32_t> &ci = cluster_lists[groups[g][gc]];
					for (uint32_t i = 0; i < ci.size(); i++) {
						int32_t &vg = vertex_group[ci[i]];
						if (vg == -1) {
							vg = (int32_t)g;
						} else if (vg != (int32_t)g) {
							vg = -2; // boundary
						}
					}
				}
			}
			LocalVector<unsigned char> locks;
			locks.resize(pool.size());
			for (uint32_t v = 0; v < locks.size(); v++) {
				locks[v] = vertex_group[v] == -2 ? meshopt_SimplifyVertex_Lock : 0;
			}

			// -------------------------------------------- simplify each group
			LocalVector<uint32_t> next_members;
			int stuck_groups = 0;
			int stuck_tris = 0;

			for (uint32_t g = 0; g < groups.size(); g++) {
				LocalVector<uint32_t> merged;
				for (uint32_t gc = 0; gc < groups[g].size(); gc++) {
					const LocalVector<uint32_t> &ci = cluster_lists[groups[g][gc]];
					for (uint32_t i = 0; i < ci.size(); i++) {
						merged.push_back(ci[i]);
					}
				}
				size_t target = (merged.size() / 3 / 2) * 3;
				target = MAX(target, (size_t)3);

				// Attribute-free simplification: the returned error is then pure
				// positional deviation in mesh units, which is what the projected
				// screen-space LOD metric needs (normal-weighted errors inflate it
				// and make the runtime cut overly conservative).
				LocalVector<uint32_t> simplified;
				simplified.resize(merged.size());
				float simplify_error = 0.0f;
				size_t out_count = meshopt_simplifyWithAttributes(simplified.ptr(),
						merged.ptr(), merged.size(), pool_f, pool.size(), sizeof(float) * 3,
						nullptr, 0, nullptr, 0,
						locks.ptr(), target, FLT_MAX,
						meshopt_SimplifySparse | meshopt_SimplifyErrorAbsolute,
						&simplify_error);
				simplified.resize(out_count);

				if (out_count > (size_t)(merged.size() * STUCK_RATIO)) {
					// stuck: children remain DAG roots (parent_err = INF)
					stuck_groups++;
					stuck_tris += merged.size() / 3;
					continue;
				}

				// monotonic error + merged sphere, shared by the whole group
				float max_child_err = 0.0f;
				LocalVector<Vector3> child_centers;
				LocalVector<float> child_radii;
				for (uint32_t gc = 0; gc < groups[g].size(); gc++) {
					BuildCluster &child = registry[level_members[groups[g][gc]]];
					max_child_err = MAX(max_child_err, child.self_err);
					child_centers.push_back(child.self_c);
					child_radii.push_back(child.self_r);
				}
				float group_err = max_child_err + MAX(simplify_error, 1e-7f);
				Vector3 group_c;
				float group_r;
				merge_spheres(child_centers, child_radii, group_c, group_r);

				for (uint32_t gc = 0; gc < groups[g].size(); gc++) {
					BuildCluster &child = registry[level_members[groups[g][gc]]];
					child.parent_err = group_err;
					child.parent_c = group_c;
					child.parent_r = group_r;
				}

				// split into next-level clusters
				LocalVector<LocalVector<uint32_t>> sub_clusters;
				clusterize(simplified, pool_f, pool.size(), sub_clusters);
				for (uint32_t s = 0; s < sub_clusters.size(); s++) {
					BuildCluster bc;
					bc.indices = sub_clusters[s];
					bc.level = level + 1;
					bc.self_err = group_err;
					bc.self_c = group_c;
					bc.self_r = group_r;
					registry.push_back(bc);
					next_members.push_back(registry.size() - 1);
				}
			}

			if (p_verbose && stuck_groups > 0) {
				print_line(vformat("[NaniteBuilder]   %d/%d groups stuck, %d tris kept as DAG roots",
						stuck_groups, (int)groups.size(), stuck_tris));
			}
			if (next_members.is_empty()) {
				break;
			}
			level_members = next_members;
			level++;
		}

		// ------------------------------------------------------------------ bake
		int count = registry.size();
		if (count > 16384) {
			ERR_PRINT(vformat("NaniteBuilder: %d clusters exceeds the 16384 data-texture row limit.", count));
		}

		Ref<NaniteMesh> out;
		out.instantiate();
		out->set_cluster_count(count);
		out->set_leaf_tri_count(leaf_tris);
		out->set_level_count(level + 1);
		out->set_source_aabb(aabb);

		Vector<float> blob;
		blob.resize((int64_t)count * NaniteMesh::FLOATS_PER_CLUSTER);
		float *blob_w = blob.ptrw();
		memset(blob_w, 0, (size_t)blob.size() * sizeof(float));
		Vector<int32_t> tri_counts;
		tri_counts.resize(count);
		Vector<int32_t> lod_levels;
		lod_levels.resize(count);
		Vector<float> self_error;
		self_error.resize(count);
		Vector<float> parent_error;
		parent_error.resize(count);
		Vector<float> self_sphere;
		self_sphere.resize(count * 4);
		Vector<float> parent_sphere;
		parent_sphere.resize(count * 4);
		Vector<float> bound_sphere;
		bound_sphere.resize(count * 4);

		int leaves = 0;
		for (int i = 0; i < count; i++) {
			const BuildCluster &bc = registry[i];
			int tri_count = bc.baked_pos.size() / 3;
			tri_counts.write[i] = tri_count;
			lod_levels.write[i] = bc.level;
			self_error.write[i] = bc.self_err;
			parent_error.write[i] = bc.parent_err;
			if (bc.level == 0) {
				leaves++;
			}

			int64_t base = (int64_t)i * NaniteMesh::FLOATS_PER_CLUSTER;
			for (uint32_t v = 0; v < bc.baked_pos.size(); v++) {
				int64_t o = base + (int64_t)v * 8;
				const Vector3 &p = bc.baked_pos[v];
				const Vector3 &n = bc.baked_nrm[v];
				blob_w[o + 0] = p.x;
				blob_w[o + 1] = p.y;
				blob_w[o + 2] = p.z;
				blob_w[o + 3] = (float)bc.level;
				blob_w[o + 4] = n.x;
				blob_w[o + 5] = n.y;
				blob_w[o + 6] = n.z;
				blob_w[o + 7] = 0.0f;
			}

			int s4 = i * 4;
			self_sphere.write[s4 + 0] = bc.self_c.x;
			self_sphere.write[s4 + 1] = bc.self_c.y;
			self_sphere.write[s4 + 2] = bc.self_c.z;
			self_sphere.write[s4 + 3] = bc.self_r;
			parent_sphere.write[s4 + 0] = bc.parent_c.x;
			parent_sphere.write[s4 + 1] = bc.parent_c.y;
			parent_sphere.write[s4 + 2] = bc.parent_c.z;
			parent_sphere.write[s4 + 3] = bc.parent_r;
			bound_sphere.write[s4 + 0] = bc.bound_c.x;
			bound_sphere.write[s4 + 1] = bc.bound_c.y;
			bound_sphere.write[s4 + 2] = bc.bound_c.z;
			bound_sphere.write[s4 + 3] = bc.bound_r;
		}

		out->set_vertex_blob(blob);
		out->set_tri_counts(tri_counts);
		out->set_lod_levels(lod_levels);
		out->set_self_error(self_error);
		out->set_parent_error(parent_error);
		out->set_self_sphere(self_sphere);
		out->set_parent_sphere(parent_sphere);
		out->set_bound_sphere(bound_sphere);
		out->set_leaf_cluster_count(leaves);

		if (p_verbose) {
			print_line(vformat("[NaniteBuilder] done: %d clusters, %d levels, %.1fs",
					count, out->get_level_count(),
					(OS::get_singleton()->get_ticks_msec() - t_start) / 1000.0));
		}
		return out;
	}
}

void NaniteBuilder::_bind_methods() {
	ClassDB::bind_static_method("NaniteBuilder", D_METHOD("build_from_mesh", "mesh", "surface", "verbose"), &NaniteBuilder::build_from_mesh, DEFVAL(0), DEFVAL(true));
	ClassDB::bind_static_method("NaniteBuilder", D_METHOD("build_from_arrays", "positions", "indices", "verbose"), &NaniteBuilder::build_from_arrays, DEFVAL(true));
}
