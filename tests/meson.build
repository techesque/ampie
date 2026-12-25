test_support = static_library('test-support', 'check.cpp', include_directories: root_inc)
test_deps = [ampie_dsp_dep, declare_dependency(link_with: test_support), threads_dep]

ampie_tests = executable('ampie-tests',
  'main.cpp', 'test_cabinet.cpp', 'test_chain.cpp', 'test_modules.cpp', 'test_preset.cpp',
  dependencies: test_deps)

foreach name : [
  'silence', 'decays_to_silence', 'extreme_automation',
  'extreme_settings_clean', 'extreme_settings_crunch', 'extreme_settings_lead',
  'invalid_input', 'internal_fault', 'block_sizes', 'in_place_processing',
  'sample_rates', 'mute_and_bypass', 'smooth_changes', 'voicings_differ',
  'usable_default_level',
  'halfband_filters', 'aliasing', 'tone_controls', 'presence_control',
  'noise_gate', 'limiter',
  'ir_convolution', 'ir_preparation', 'ir_files', 'cabinet_switching',
  'ir_handover_threads',
  'preset_round_trip', 'preset_rejects_malformed', 'param_bank',
]
  test(name, ampie_tests, args: name, timeout: 120)
endforeach

# Replaces the C allocator, which only works with glibc and without sanitizers.
if cpp.has_function('__libc_malloc') and get_option('b_sanitize') in [[], 'none']
  test('no_allocations', executable('test-allocations',
    'main.cpp', 'test_allocations.cpp',
    # Keeps the compiler from assuming what new/delete/malloc do.
    cpp_args: ['-fno-builtin'],
    dependencies: test_deps))
endif

test('render_tool',
  executable('test-render', 'test_render.cpp', dependencies: test_deps),
  args: [ampie_render, meson.project_source_root() / 'presets'])

benchmark('realtime_load', executable('ampie-benchmark', 'benchmark.cpp', dependencies: test_deps), verbose: true)
