# Advertise Open With support. Only an explicit user action requests a default.
set(DOCUMENT_TYPES "")
set(IMPORTED_TYPES "")
foreach(ext apk apks apkm xapk aab dex smali)
    set(role Viewer)
    set(parent public.data)
    if(ext STREQUAL "smali")
        set(role Editor)
        set(parent public.plain-text)
    endif()
    string(TOUPPER "${ext}" title)
    set(identifier "org.apkstudio.${ext}")
    string(APPEND DOCUMENT_TYPES
        "        <dict>
            <key>CFBundleTypeName</key><string>${title}</string>
            <key>CFBundleTypeRole</key><string>${role}</string>
            <key>LSHandlerRank</key><string>Alternate</string>
            <key>LSItemContentTypes</key><array><string>${identifier}</string></array>
            <key>CFBundleTypeExtensions</key><array><string>${ext}</string></array>
        </dict>\n")
    string(APPEND IMPORTED_TYPES
        "        <dict>
            <key>UTTypeIdentifier</key><string>${identifier}</string>
            <key>UTTypeDescription</key><string>${title}</string>
            <key>UTTypeConformsTo</key><array><string>${parent}</string></array>
            <key>UTTypeTagSpecification</key>
            <dict><key>public.filename-extension</key><array><string>${ext}</string></array></dict>
        </dict>\n")
endforeach()
