# SPDX-FileCopyrightText: 2026 James Rudge
# SPDX-License-Identifier: GPL-3.0-or-later

# Named after the application ID, so that desktops match the window to it.
#
# With PipeWire, pw-jack makes the program use PipeWire's version of the JACK
# library. Where it is not installed, there is a real JACK server instead.
ampie_command = '"' + get_option('prefix') / get_option('bindir') / 'ampie"'
if find_program('pw-jack', required: false).found()
  ampie_command = 'pw-jack ' + ampie_command
endif

desktop_file = configure_file(
  input: 'org.ampie.Ampie.desktop.in',
  output: 'org.ampie.Ampie.desktop',
  configuration: {'command': ampie_command},
  install_dir: get_option('datadir') / 'applications')

install_data('org.ampie.Ampie.svg',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / 'scalable' / 'apps')
