project('android_translation_layer', ['c', 'java'], default_options: ['b_lundef=false'])

gnome = import('gnome')
fs = import('fs')

incdir_dep = declare_dependency(include_directories: '.')
add_project_dependencies(incdir_dep, language: 'c')

cc = meson.get_compiler('c')
dir_base = meson.current_source_dir()
builddir_base = meson.current_build_dir()
libart_dep = dependency('art-standalone')
libdl_bio_dep = [
	cc.find_library('dl_bio')
]
libc_bio_dep = [
	cc.find_library('c_bio')
]
art_incdir_dep = declare_dependency(include_directories: libart_dep.get_variable(pkgconfig: 'includedir'))

bootclasspath = get_option('core_jar_path')
d8 = [find_program('java', native: true), '-cp', get_option('r8_jar_path'), 'com.android.tools.r8.D8', '--release', '--min-api', '26', '--lib', bootclasspath]

marshal_files = gnome.genmarshal('marshal',
	sources: 'src/api-impl-jni/widgets/marshal.list',
	valist_marshallers: true,
	internal: true,
)

# framework-res.apk, first: aapt writes R.java, too
subdir('res/framework-res')

# hax.jar
subdir('src/api-impl')

# api-impl.jar
custom_target('api-impl.jar', build_by_default: true, input: [hax_jar], output: ['api-impl.jar'],
              install: true,
              install_dir : get_option('libdir') / 'java/dex/android_translation_layer',
              command: [d8, '--output', join_paths(builddir_base, 'api-impl.jar'), hax_jar.full_path()])

# gstub.jar
subdir('src/gstub')

custom_target('gstub.jar', build_by_default: true, input: [gstub_jar], output: ['gstub.jar'],
              install: true,
              install_dir : get_option('libdir') / 'java/dex/android_translation_layer',
              command: [d8, '--classpath', hax_jar.full_path(), '--output', join_paths(builddir_base, 'gstub.jar'), gstub_jar.full_path()])

# ghax.jar
subdir('src/ghax')

custom_target('ghax.jar', build_by_default: true, input: [ghax_jar], output: ['ghax.jar'],
              install: true,
              install_dir : get_option('libdir') / 'java/dex/android_translation_layer',
              command: [d8, '--classpath', hax_jar.full_path(), '--output', join_paths(builddir_base, 'ghax.jar'), ghax_jar.full_path()])

#tools
subdir('tools/jni_upcall_gen')

upcalls_header_tgt = custom_target('upcalls.h', input: [hax_jar, 'extern_upcalls.txt'], output: ['upcalls.h'],
                                   command: [jni_upcall_gen[0], '--jar-file', '@INPUT0@', '-d', meson.current_build_dir()+'/upcalls.h',
                                             '--classpath', bootclasspath, '--short-class-names', '@INPUT1@'])

upcalls_header = declare_dependency(sources: upcalls_header_tgt)

# TODO: switch everything over from relative paths and move this to src/shared_includes
shared_includes_dir = include_directories('src/api-impl-jni/')

# gx's side of what the console program does for the layer
gx = get_option('gx')
add_project_arguments('-I' + gx, language: 'c')
gxhost = shared_library('gxhost', gx / 'guest/gxhost.c', install: true)
shared_library('OpenSLES', 'src/libandroid/opensles.c', soversion: 1, install: true)

# libandroid
libandroid_so = shared_library('android', [
                                          	'src/libandroid/asset_manager.c',
                                          	'src/libandroid/avcodec.c',
                                          	'src/libandroid/bitmap.c',
                                          	'src/libandroid/configuration.c',
                                          	'src/libandroid/egl.c',
                                          	'src/libandroid/input.c',
                                          	'src/libandroid/looper.c',
                                          	'src/libandroid/media.c',
                                          	'src/libandroid/mpv.c',
                                          	'src/libandroid/native_window.c',
                                          	'src/libandroid/original.c',
                                          	'src/libandroid/sensor.c',
                                          	'src/libandroid/trace.c',
                                          	'src/libandroid/vlc.c',
                                          ],
                                          include_directories: shared_includes_dir,
                                          install: true,
                                          soversion: 0,
                                          dependencies: [
                                          	dependency('gtk4'), dependency('jni'),
                                          	art_incdir_dep, upcalls_header
                                          ],
                                          link_with: [ gxhost ],
                                          c_args: [
                                          	'-D_LARGEFILE64_SOURCE',
                                          ])

wayland_protos_dep = dependency('wayland-protocols', version: '>=1.12')

# wayland protocols for osk
subdir('protocol')

libtranslationlayer_so = shared_library('translation_layer_main', [
                                                                  	'src/api-impl-jni/android_content_res_AssetManager.c',
                                                                  	'src/api-impl-jni/android_opengl_GLES20.c',
                                                                  	'src/api-impl-jni/android_os_Environment.c',
                                                                  	'src/api-impl-jni/android_os_MessageQueue.c',
                                                                  	'src/api-impl-jni/android_os_SystemClock.c',
                                                                  	'src/api-impl-jni/android_util_Log.c',
                                                                  	'src/api-impl-jni/android_view_Window.c',
                                                                  	'src/api-impl-jni/app/android_app_Activity.c',
                                                                  	'src/api-impl-jni/app/android_app_Dialog.c',
                                                                        'src/api-impl-jni/android_inputmethodservice_InputMethodService.c',
                                                                  	'src/api-impl-jni/AssetInputStream.c',
                                                                  	'src/api-impl-jni/audio/android_media_AudioTrack.c',
                                                                  	'src/api-impl-jni/com_google_android_gles_jni_GLImpl.c',
                                                                  	'src/api-impl-jni/content/android_content_ClipboardManager.c',
                                                                  	'src/api-impl-jni/content/android_content_ContentResolver.c',
                                                                  	'src/api-impl-jni/content/android_content_Context.c',
                                                                  	'src/api-impl-jni/content/android_content_res_XmlBlock.c',
                                                                  	'src/api-impl-jni/database/android_database_SQLiteCommon.c',
                                                                  	'src/api-impl-jni/database/android_database_SQLiteConnection.c',
                                                                  	'src/api-impl-jni/database/android_database_SQLiteGlobal.c',
                                                                  	'src/api-impl-jni/egl/com_google_android_gles_jni_EGLImpl.c',
                                                                  	'src/api-impl-jni/graphics/NinePatchPaintable.c',
                                                                  	'src/api-impl-jni/graphics/NinePatchPaintable.c',
                                                                  	'src/api-impl-jni/graphics/android_atl_GskCanvas.c',
                                                                  	'src/api-impl-jni/graphics/android_graphics_Bitmap.c',
                                                                  	'src/api-impl-jni/graphics/android_graphics_BitmapFactory.c',
                                                                  	'src/api-impl-jni/graphics/android_graphics_Matrix.c',
                                                                  	'src/api-impl-jni/graphics/android_graphics_Paint.c',
                                                                  	'src/api-impl-jni/graphics/android_graphics_Typeface.c',
                                                                  	'src/api-impl-jni/graphics/painting.c',
                                                                  	'src/api-impl-jni/graphics/android_graphics_Shader.c',
                                                                  	'src/api-impl-jni/graphics/android_graphics_Path.c',
                                                                  	'src/api-impl-jni/graphics/android_graphics_Region.c',
                                                                  	'src/api-impl-jni/graphics/android_view_RenderNode.c',
                                                                  	'src/api-impl-jni/graphics/android_graphics_drawable_Drawable.c',
                                                                  	'src/api-impl-jni/graphics/android_graphics_drawable_NinePatchDrawable.c',
                                                                  	'src/api-impl-jni/media/android_media_MediaCodec.c',
                                                                  	'src/api-impl-jni/media/android_media_MediaPlayer.c',
                                                                  	'src/api-impl-jni/net/android_net_ConnectivityManager.c',
                                                                  	'src/api-impl-jni/os/android_os_Process.c',
                                                                  	'src/api-impl-jni/text/android_text_Layout.c',
                                                                  	'src/api-impl-jni/util.c',
                                                                  	'src/api-impl-jni/handle_cache.c',
                                                                  	'src/api-impl-jni/views/AndroidLayout.c',
                                                                  	'src/api-impl-jni/views/android_view_inputmethod_InputMethodManager.c',
                                                                  	'src/api-impl-jni/views/android_view_Choreographer.c',
                                                                  	'src/api-impl-jni/views/android_view_View.c',
                                                                  	'src/api-impl-jni/views/android_view_ViewGroup.c',
                                                                  	'src/api-impl-jni/views/android_view_ViewTreeObserver.c',
                                                                  	'src/api-impl-jni/views/android_view_WindowManagerImpl.c',
                                                                  	'src/api-impl-jni/widgets/WrapperWidget.c',
                                                                  	'src/api-impl-jni/widgets/android_view_SurfaceView.c',
                                                                  	'src/api-impl-jni/widgets/android_webkit_WebView.c',
                                                                  	'src/api-impl-jni/widgets/qrcodegen.c',
                                                                  	'src/api-impl-jni/widgets/android_widget_CheckBox.c',
                                                                  	'src/api-impl-jni/widgets/android_widget_CompoundButton.c',
                                                                  	'src/api-impl-jni/widgets/android_widget_PopupWindow.c',
                                                                  	'src/api-impl-jni/widgets/android_widget_RadioButton.c',
                                                                  	'src/api-impl-jni/widgets/android_widget_ScrollView.c',
                                                                  	'src/api-impl-jni/widgets/android_widget_Spinner.c',
                                                                  	'src/api-impl-jni/widgets/android_widget_SeekBar.c',
                                                                  	'src/api-impl-jni/widgets/android_widget_TextView.c',
                                                                        wl_proto_headers,
                                                                        wl_proto_sources,
                                                                  ] + marshal_files,
                                                                  include_directories: shared_includes_dir,
                                                                  install: true,
                                                                  install_dir : get_option('libdir') / 'java/dex/android_translation_layer/natives',
                                                                  install_rpath: '$ORIGIN/:' + get_option('prefix') / get_option('libdir') / 'art',
                                                                  dependencies: [
                                                                  	dependency('gtk4', version: '>=4.14'), dependency('gl'), dependency('egl'), dependency('wayland-client'), dependency('jni'),
                                                                  	dependency('sqlite3'), dependency('libavcodec', version: '>=59'), dependency('libdrm'),
                                                                  	dependency('libswscale'), dependency('fontconfig'), dependency('pangoft2'), dependency('libwebp'), dependency('libjpeg'),
                                                                        libart_dep, wayland_protos_dep, upcalls_header
                                                                  ],
                                                                  link_with: [ libandroid_so, gxhost ],
                                                                  c_args: [
                                                                  	'-D_LARGEFILE64_SOURCE',
                                                                  ])

# atl.gresources.xml
resources = gnome.compile_resources('com.gitlab.android_translation_layer.android_translation_layer', files('src/main-executable/atl.gresource.xml'))

executable('android-translation-layer', [
                                        	'src/main-executable/main.c',
                                        	'src/main-executable/bionic_compat.c',
                                        	'src/main-executable/libc_bio_path_overrides.c',
                                        	resources
                                        ],
                                        include_directories: shared_includes_dir,
                                        install: true,
                                        dependencies: [
                                        	dependency('gtk4'), dependency('jni'), declare_dependency(link_with: libtranslationlayer_so), libart_dep, dependency('dl'), libdl_bio_dep, libc_bio_dep, dependency('fontconfig'), upcalls_header
                                        ],
                                        link_args: [
                                        	'-rdynamic'
                                        ],
                                        install_rpath: get_option('prefix') / get_option('libdir') / 'art' + ':' +
                                                       get_option('prefix') / get_option('libdir') / 'java/dex/android_translation_layer/natives',
                                        c_args: [
						'-DINSTALL_DATADIR="'+join_paths(get_option('prefix'), get_option('datadir'))+'"'
                                        ])
