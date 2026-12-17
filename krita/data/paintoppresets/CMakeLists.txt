install( FILES
a\)_Eraser_Circle.kpp
b\)_Basic-5_Size_default.kpp
j\)_WaterC_Basic_Lines-Dry.kpp
j\)_WaterC_Basic_Lines-Wet.kpp
j\)_WaterC_Basic_Lines-Wet-Pattern.kpp
j\)_WaterC_Basic_Round-Fringe_02.kpp
j\)_WaterC_Basic_Round-Grain.kpp
j\)_WaterC_Basic_Round-Grunge.kpp
j\)_WaterC_Flat_Big-Grain_Tilt.kpp
j\)_WaterC_Flat_Decay_Tilt.kpp
j\)_WaterC_Special_Blobs.kpp
j\)_WaterC_Special_Splats.kpp
j\)_WaterC_Spread.kpp
j\)_WaterC_Spread-Pattern.kpp
j\)_WaterC_Spread_WideArea.kpp
j\)_WaterC_Water-Pattern.kpp
DESTINATION  ${KDE_INSTALL_DATADIR}/krita/paintoppresets)

install( FILES
    "Favorites.tag"
    "Pixel_Art.tag"
    Digital.tag        
    Erasers.tag
    FX.tag   
    Ink.tag  
    Paint.tag        
    Sketch.tag
    Textures.tag
DESTINATION  ${KDE_INSTALL_DATADIR}/krita/paintoppresets)

# Only needs the existing build-host interpreter and its standard library.
if(Python_EXECUTABLE)
    set(ex_ink_source "${CMAKE_CURRENT_SOURCE_DIR}/b)_Basic-5_Size_default.kpp")
    set(ex_ink_generator "${CMAKE_CURRENT_SOURCE_DIR}/generate_krita_ex_ink.py")
    set(ex_ink_preset "${CMAKE_CURRENT_BINARY_DIR}/Krita_EX_Ink.kpp")
    add_custom_command(
        OUTPUT "${ex_ink_preset}"
        COMMAND "${Python_EXECUTABLE}" "${ex_ink_generator}" "${ex_ink_source}" "${ex_ink_preset}"
        DEPENDS "${ex_ink_generator}" "${ex_ink_source}"
        COMMENT "Generating Krita EX Ink brush preset"
        VERBATIM
    )
    add_custom_target(krita_ex_ink_preset ALL DEPENDS "${ex_ink_preset}")
    install(FILES "${ex_ink_preset}" DESTINATION ${KDE_INSTALL_DATADIR}/krita/paintoppresets)
endif()


# The starter tag is additive; keep the user's own Favorites and selections.
set(ex_ink_tag_entry "")
if(TARGET krita_ex_ink_preset)
    set(ex_ink_tag_entry "Krita_EX_Ink.kpp,")
endif()
configure_file(Krita_EX_Essentials.tag.in Krita_EX_Essentials.tag @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/Krita_EX_Essentials.tag"
        DESTINATION ${KDE_INSTALL_DATADIR}/krita/paintoppresets)
