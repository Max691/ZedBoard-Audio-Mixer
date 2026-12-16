# Codec PCM crosses as held words. Frame-ready passes through the synchronizer
# before the ADC word is captured. DAC words are held until the next I2S frame.
set audio_mmcm [get_cells -hier -filter {REF_NAME == MMCME2_ADV && NAME =~ *i_clocking/mmcm_adv_inst}]
set input_clock [get_clocks -of_objects [get_pins -of_objects $audio_mmcm -filter {REF_PIN_NAME == CLKIN1}]]
set audio_clock [get_clocks -of_objects [get_pins -of_objects $audio_mmcm -filter {REF_PIN_NAME == CLKOUT0}]]
set_false_path -from $input_clock -to $audio_clock
set_false_path -from $audio_clock -to $input_clock
