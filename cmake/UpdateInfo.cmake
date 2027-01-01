# Після збирання інсталятора CPack запускає цей файл, і поруч з інсталятором з'являється update.json.
# Його треба додати до випуску на GitHub: за ним програма дізнається про нову версію.
# Поля ті самі, що у відповіді GitHub API про випуск, тому обидві читає той самий код.
foreach(file IN LISTS CPACK_PACKAGE_FILES)
    get_filename_component(name "${file}" NAME)
    if(NOT name STREQUAL "Clashless-${CPACK_PACKAGE_VERSION}-Windows.exe")
        continue()
    endif()
    file(SIZE "${file}" size)
    file(SHA256 "${file}" sha256)
    file(WRITE "${CPACK_PACKAGE_DIRECTORY}/update.json" "{
  \"tag_name\": \"v${CPACK_PACKAGE_VERSION}\",
  \"draft\": false,
  \"prerelease\": false,
  \"assets\": [
    {
      \"name\": \"${name}\",
      \"size\": ${size},
      \"digest\": \"sha256:${sha256}\",
      \"browser_download_url\": \"https://github.com/OJDrey/Clashless/releases/download/v${CPACK_PACKAGE_VERSION}/${name}\"
    }
  ]
}
")
endforeach()
