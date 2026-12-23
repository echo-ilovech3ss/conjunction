# Presets for the interactive Conjunction installer. Never add disk commands
# (clearpart, autopart, ignoredisk, zerombr) here: the user picks the disk.
rootpw --lock
%include /usr/share/anaconda/conjunction-source.ks

%pre --interpreter=/usr/bin/bash --log=/tmp/conjunction-source.log
/usr/share/anaconda/conjunction-detect-source.sh /usr/share/anaconda/conjunction-source.ks
%end
