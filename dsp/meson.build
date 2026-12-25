ampie_dsp = static_library('ampie-dsp',
  'amp_chain.cpp',
  'cab_ir.cpp',
  'cabinet.cpp',
  'halfband.cpp',
  'noise_gate.cpp',
  'params.cpp',
  'power_amp.cpp',
  'preamp.cpp',
  'preset.cpp',
  'text_file.cpp',
  'tone_stack.cpp',
  'voicing.cpp',
  include_directories: root_inc,
  dependencies: [sndfile_dep, json_dep])

ampie_dsp_dep = declare_dependency(
  link_with: ampie_dsp,
  include_directories: root_inc,
  dependencies: [sndfile_dep, json_dep])
