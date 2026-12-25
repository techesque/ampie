# SPDX-FileCopyrightText: 2026 James Rudge
# SPDX-License-Identifier: GPL-3.0-or-later

project('ampie', 'cpp',
  version: '0.1.0',
  license: 'GPL-3.0-or-later',
  license_files: 'LICENSE',
  meson_version: '>= 1.6.0',
  default_options: [
    'cpp_std=c++20',
    'warning_level=3',
    # Real-time DSP is unusable at -O0, so default to an optimised build.
    'buildtype=release',
  ])

cpp = meson.get_compiler('cpp')

# Deliberately not -ffast-math: NaN/Inf detection has to keep working.
add_project_arguments(
  cpp.get_supported_arguments('-fno-math-errno', '-fno-trapping-math', '-Wshadow'),
  language: 'cpp')

root_inc = include_directories('.')

sndfile_dep = dependency('sndfile')
json_dep = dependency('nlohmann_json')
jack_dep = dependency('jack')
threads_dep = dependency('threads')
# As a system dependency, so that warnings in its headers are not reported.
gtkmm_dep = dependency('gtkmm-4.0', version: '>= 4.14', include_type: 'system')

gnome = import('gnome')

subdir('dsp')
subdir('audio')
subdir('ui')
subdir('data')
subdir('man')
subdir('tools')
subdir('tests')
