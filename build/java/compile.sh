cd /s; export JAVA_HOME=/usr/lib/jvm/java-17-openjdk; J=$JAVA_HOME/bin/javac; find . -name '*.java' | sort > /tmp/l
B=/usr/lib/java; $J -source 1.8 -target 1.8 -bootclasspath $B/core-all_classes.jar:$B/core-junit_classes.jar:$B/junit-runner_classes.jar -nowarn -Xmaxerrs 9000 -encoding UTF-8 -d /tmp/x @/tmp/l > /o/javac.txt 2>&1; tail -3 /o/javac.txt; grep -c 'error:' /o/javac.txt
