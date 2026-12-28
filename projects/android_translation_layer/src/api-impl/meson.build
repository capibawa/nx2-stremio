# all .java files here (build.xml), and what aapt writes. Meson does not see when one changes: build/layer.sh begins anew each time
java_args = [
	'-bootclasspath', bootclasspath,
	'-source', '1.8', '-target', '1.8',
	'-encoding', 'UTF-8',
	'-Xlint:-deprecation', # we implement deprecated APIs
	'-parameters', # include parameter names in the class files (needed by upcall wrapper generator)
	'-h', join_paths(dir_base, 'src/api-impl-jni/generated_headers')
]

hax_jar = custom_target('hax',
                        output: 'hax.jar',
                        command: [find_program('ant'),
                                 '-buildfile', files('build.xml'),
                                 '-Dbasedir=' + builddir_base,
                                 '-Dsrcdir=' + meson.current_source_dir(),
                                 '-Djarfile=@OUTPUT@',
                                 '-Dbuild=@PRIVATE_DIR@',
                                 '-Djavaargs=' + ' '.join(java_args),
                        ],
                        depend_files: ['build.xml'],
                        depends: [framework_res],
)
