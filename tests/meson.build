# SPDX-FileCopyrightText: 2026 James Rudge
# SPDX-License-Identifier: GPL-3.0-or-later

test_support = static_library('test-support', 'check.cpp', include_directories: root_inc)
test_deps = [ampie_dsp_dep, declare_dependency(link_with: test_support), threads_dep]

ampie_tests = executable('ampie-tests',
  'main.cpp', 'test_cabinet.cpp', 'test_chain.cpp', 'test_effects.cpp',
  'test_modules.cpp', 'test_preset.cpp',
  dependencies: test_deps)

foreach name : [
  'silence', 'decays_to_silence', 'extreme_automation',
  'extreme_settings_clean', 'extreme_settings_crunch', 'extreme_settings_lead',
  'invalid_input', 'internal_fault', 'block_sizes', 'in_place_processing',
  'sample_rates', 'mute_and_bypass', 'smooth_changes', 'voicings_differ',
  'usable_default_level',
  'halfband_filters', 'aliasing', 'tone_controls', 'presence_control',
  'noise_gate', 'limiter',
  'effects_off_change_nothing', 'effects_at_maximum', 'effects_are_heard',
  'compressor_position', 'stereo_output', 'effects_stereo',
  'delay_line', 'effects_silence', 'effects_switched_off', 'effects_extreme_settings',
  'effects_stay_stable', 'effects_block_sizes', 'effects_switching', 'effects_smooth_controls',
  'effects_reset', 'compressor', 'tremolo', 'vibrato', 'chorus', 'spring_reverb',
  'spring_reverb_drip', 'spring_reverb_aliasing', 'room_reverb', 'reverbs_decay_to_silence',
  'ir_convolution', 'ir_preparation', 'ir_files', 'cabinet_switching',
  'ir_handover_threads',
  'preset_round_trip', 'preset_versions', 'preset_rejects_malformed', 'preset_ir_file', 'param_bank',
]
  test(name, ampie_tests, args: name, timeout: 120)
endforeach

# Replaces the C allocator, which only works with glibc and without sanitizers.
if cpp.has_function('__libc_malloc') and get_option('b_sanitize') in [[], 'none']
  test('no_allocations', executable('test-allocations',
    'main.cpp', 'test_allocations.cpp',
    # Keeps the compiler from assuming what new/delete/malloc do.
    cpp_args: ['-fno-builtin'],
    dependencies: [ampie_audio_dep, test_deps]))
endif

test('render_tool',
  executable('test-render', 'test_render.cpp', dependencies: test_deps),
  args: [ampie_render, meson.project_source_root() / 'presets'])

ampie_audio_tests = executable('ampie-audio-tests',
  'main.cpp', 'test_live_chain.cpp', 'test_port_names.cpp',
  dependencies: [ampie_audio_dep, test_deps])

foreach name : [
  'live_starts_muted', 'live_missing_buffers', 'live_rate_change', 'live_unsupported_rate',
  'live_ir_errors', 'live_restart_is_silent', 'live_peak_levels', 'live_stereo', 'live_threads',
  'port_names',
]
  test(name, ampie_audio_tests, args: name, timeout: 120)
endforeach

# Runs the engine against a private PipeWire server with simulated devices. It
# never touches the user's own session, and is skipped if PipeWire is missing.
pipewire = find_program('pipewire', required: false)
pw_metadata = find_program('pw-metadata', required: false)
pw_jack = find_program('pw-jack', required: false)
if pipewire.found() and pw_metadata.found() and pw_jack.found()
  test('audio_engine', pw_jack,
    args: [
      executable('test-audio-engine', 'test_audio_engine.cpp', dependencies: [ampie_audio_dep, test_deps]),
      pipewire, pw_metadata, files('pipewire-test.conf'), ampie_live,
    ],
    timeout: 120)
endif

ampie_ui_tests = executable('ampie-ui-tests',
  'main.cpp', 'test_preset_library.cpp', 'test_session.cpp', 'test_ui_logic.cpp',
  dependencies: [ampie_ui_dep, test_deps])

foreach name : [
  'knob_steps', 'knob_dragging', 'slider_positions', 'meter_movement', 'display_texts', 'device_choices', 'preset_choices',
  'starter_presets', 'preset_library', 'preset_library_names', 'preset_library_problems',
  'session_round_trip', 'session_from_before_effects', 'session_damaged', 'session_engine',
]
  test(name, ampie_ui_tests, args: name)
endforeach

# Runs the window on a display server of its own, so nothing appears on screen.
broadwayd = find_program('gtk4-broadwayd', required: false)
if broadwayd.found() and pipewire.found() and pw_jack.found()
  test('window', pw_jack,
    args: [
      executable('test-window', 'test_window.cpp', dependencies: [ampie_ui_dep, test_deps]),
      broadwayd, pipewire, files('pipewire-test.conf'), ampie,
    ],
    timeout: 120)
endif

desktop_file_validate = find_program('desktop-file-validate', required: false)
if desktop_file_validate.found()
  test('desktop_file', desktop_file_validate, args: desktop_file)
endif

benchmark('realtime_load', executable('ampie-benchmark', 'benchmark.cpp', dependencies: test_deps), verbose: true)
