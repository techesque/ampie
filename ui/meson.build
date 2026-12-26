# SPDX-FileCopyrightText: 2026 James Rudge
# SPDX-License-Identifier: GPL-3.0-or-later

ampie_ui = static_library('ampie-ui',
  'choice_box.cpp',
  'display_text.cpp',
  'effect_section.cpp',
  'knob.cpp',
  'knob_model.cpp',
  'main_window.cpp',
  'message_bar.cpp',
  'meter.cpp',
  'meter_ballistics.cpp',
  'preset_library.cpp',
  'session.cpp',
  'slider.cpp',
  'slider_model.cpp',
  'theme.cpp',
  gnome.compile_resources('ampie-resources', 'ampie.gresource.xml'),
  include_directories: root_inc,
  dependencies: [ampie_audio_dep, gtkmm_dep])

# link_whole keeps the resources, which nothing refers to by name.
ampie_ui_dep = declare_dependency(
  link_whole: ampie_ui,
  dependencies: [ampie_audio_dep, gtkmm_dep])

ampie = executable('ampie', 'main.cpp',
  dependencies: ampie_ui_dep,
  install: true)
