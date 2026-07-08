/**************************************************************************/
/*  nanite_builder.h                                                      */
/**************************************************************************/
/* Offline builder for the Nanite-style cluster LOD DAG.                 */
/*                                                                        */
/* Algorithm (Karis, "Nanite: A Deep Dive", SIGGRAPH 2021; constants and  */
/* primitives follow meshoptimizer's demo/nanite.cpp reference):          */
/*   level 0 = mesh split into clusters of <= 128 triangles               */
/*   while more than one cluster:                                         */
/*     partition ~8 adjacent clusters per group                           */
/*     simplify each group to 50% tris with group-boundary vertices locked*/
/*     group_error  = simplify_error + max(children self_error)  (monotonic)*/
/*     group_sphere = merged children self_spheres               (monotonic)*/
/*     split the simplified triangles into new <= 128-tri clusters        */
/*   children store (group_error, group_sphere) as PARENT data; the new   */
/*   clusters store the same pair as SELF data.                           */
/* Runtime cut (see NaniteInstance3D): draw a cluster iff                 */
/*   projected(self_error) <= tau  AND  projected(parent_error) > tau.    */
/**************************************************************************/

#pragma once

#include "core/object/class_db.h"
#include "core/object/object.h"
#include "scene/resources/mesh.h"

#include "nanite_mesh.h"

class NaniteBuilder : public Object {
	GDCLASS(NaniteBuilder, Object);

protected:
	static void _bind_methods();

public:
	static Ref<NaniteMesh> build_from_mesh(const Ref<Mesh> &p_mesh, int p_surface = 0, bool p_verbose = true);
	static Ref<NaniteMesh> build_from_arrays(const PackedVector3Array &p_positions, const PackedInt32Array &p_indices, bool p_verbose = true);
};
