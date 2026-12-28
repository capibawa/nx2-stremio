framework_res = custom_target('framework-res.apk',
  output : 'framework-res.apk',
  command : [find_program('aapt'), 'package', '-x', '-f', '--custom-package', 'com.android.internal', '-S', join_paths(dir_base, 'res/framework-res/res'), '-M', join_paths(dir_base, 'res/framework-res/AndroidManifest.xml'), '-J', join_paths(dir_base, 'src/api-impl/com/android/internal'), '-F', '@OUTPUT@'],
  install : true,
  install_dir : get_option('libdir') / 'java/dex/android_translation_layer')
