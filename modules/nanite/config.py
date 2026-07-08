def can_build(env, platform):
    # Requires the meshoptimizer module (enabled by default on all platforms)
    # for cluster building and locked-border simplification. Declaring the
    # dependency also orders libmodule_meshoptimizer.a after libmodule_nanite.a
    # on the linker command line so the meshopt symbols resolve.
    env.module_add_dependencies("nanite", ["meshoptimizer"])
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "NaniteMesh",
        "NaniteBuilder",
        "NaniteInstance3D",
    ]


def get_doc_path():
    return "doc_classes"
