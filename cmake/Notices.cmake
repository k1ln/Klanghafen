# Puts the license file into bundles: -DFILE=<it> "-DFOLDERS=<a;b>" ["-DSIGN=<bundle;bundle>"]
foreach(folder IN LISTS FOLDERS)
    file(MAKE_DIRECTORY "${folder}")
    file(COPY_FILE "${FILE}" "${folder}/THIRD_PARTY_LICENSES.txt" ONLY_IF_DIFFERENT)
endforeach()
# On a Mac a new file breaks a bundle's seal.
foreach(bundle IN LISTS SIGN)
    execute_process(COMMAND codesign --force --sign - "${bundle}" RESULT_VARIABLE failed)
    if(failed)
        message(FATAL_ERROR "could not sign ${bundle}")
    endif()
endforeach()
