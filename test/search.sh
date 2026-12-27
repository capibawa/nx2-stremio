# search.sh: a text typed in the search has to open the keyboard once: Stremio's field asks again when its text is confirmed, before it goes away
GX_TEXT=matrix bash test/walk.sh search || exit 1
n=$(grep -a -c 'gx: keyboard asked' out/test/search/log); echo "$([ $n = 1 ] && echo ok || echo 'not once'): search, the keyboard opened $n times"; [ $n = 1 ]
