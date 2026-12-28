# android/R.java: what apps may name. The layer itself uses com/android/internal/R.java, which has everything and is written next, over the one from here
public_r = custom_target('public-R',
  output : 'public-R.txt',
  capture : true,
  command : [find_program('aapt'), 'package', '-x', '-f', '-m', '--private-symbols', 'com.android.internal', '-S', join_paths(dir_base, 'res/framework-res/res'), '-M', join_paths(dir_base, 'res/framework-res/AndroidManifest.xml'), '-J', join_paths(dir_base, 'src/api-impl')])

framework_res = custom_target('framework-res.apk',
  output : 'framework-res.apk',
  depends : [public_r],
  command : [find_program('aapt'), 'package', '-x', '-f', '--custom-package', 'com.android.internal', '-S', join_paths(dir_base, 'res/framework-res/res'), '-M', join_paths(dir_base, 'res/framework-res/AndroidManifest.xml'), '-J', join_paths(dir_base, 'src/api-impl/com/android/internal'), '-F', '@OUTPUT@'],
  install : true,
  install_dir : get_option('libdir') / 'java/dex/android_translation_layer')
