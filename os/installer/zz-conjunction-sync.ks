# Write everything to the disk before "Successfully installed" appears. Without this, holding the
# power button on that page can lose the newest files, such as the home folder, and then nobody can sign in.
%post --nochroot
sync
%end
