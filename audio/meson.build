ampie_audio = static_library('ampie-audio',
  'audio_engine.cpp',
  'live_chain.cpp',
  'port_names.cpp',
  include_directories: root_inc,
  dependencies: [ampie_dsp_dep, jack_dep, threads_dep])

ampie_audio_dep = declare_dependency(
  link_with: ampie_audio,
  dependencies: [ampie_dsp_dep, jack_dep, threads_dep])
