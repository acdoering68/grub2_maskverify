# grub2_maskverify
Module for grub2 reducing PCR entries for measured boot

This is a module for grub2. It can be included per insmod or integrated by grub-mkimage into one image. 

The intent is to reduce the number of different PCR settings in measured boot when only very few, well known pieces differ between boots.
The need for it came up when a retry counter was used to automatically retry booting up to n times.
The reboot could be triggered for instance by a watchdog timer, and the retry counter (in grubenv) can be reset in SW when the OS has successfully started.

The approach is to use a new command "maskverify  re" before any line where the variable value is used. The parameter is a regular expression, and 
the LAST defined subexpression will be replaced before it is registered with the TPM (or similar). The command will be executed with the unmodified line. 
The maskverify command itself will be registered as is. 
Therefore, this command does not open up security risks if used correctly. 

## Example:

```
maskverify

set comp=""
maskverify "([012])xy"
regexp --set comp   "([012])x" "${autoretry}xy "
set incd="exceeded"
maskverify "([012])xx"
regexp --set 1:incd "${autoretry}xx(.)" "0xx1xx2xx3xx4"
maskverify "=(.)"
set autoretry=$incd
save_env autoretry
if [ "${comp}"]; then
 # from 05_debian
 insmod part_gpt
 insmod ext2
 search --no-floppy --fs-uuid --set=root ed836c32-61ef-4152-ae28-4d62f01b84cd
 linux  /boot/vmlinuz-6.12.94+deb13-amd64 root=UUID=ed836c32-61ef-4152-ae28-4d62f01b84cd ro  quiet
 initrd /boot/initrd.img-6.12.94+deb13-amd64
 boot
fi
```

## Building

A simple shell script for building is included for this first commit. 
The grub-devel mailing list was asked how to to this properly.
The documentation of how to build a new grub2 module on different places I found was contradictary and did not match the 
code in the debian trixie grub2 source repository. 
Any input on how to improve the building is welcome. 

For testing, a qemu-vm was used under debian, built with the following command:

``` 
virt-install \

  --name "grub-test-trixie-jgru" \

  --memory 1024 \
 
  --vcpus 1 \
  
  --machine q35 \
  
  --disk path=/var/lib/images/grub-test-trixie.qcow2,bus=virtio \
  
  --network bridge=br0,model=virtio \
  
  --graphics none \
  
  --tpm  emulator \
  
  --os-variant debian13 \
  
  --arch x86_64 \
  
  --console pty,target_type=virtio \
  
  --description "VM for GRUB and TPM testing from debootstrap" \
  
  --boot uefi
``` 

For the command sequence in the example, the recorded strings (from tpm2_eventlog /sys/kernel/security/tpm0/binary_bios_measurements | grep grub_cmd):

with masktpm and autoretry=2:

```    
    String: "grub_cmd: maskverify\0"
    String: "grub_cmd: set comp=\0"
    String: "grub_cmd: maskverify ([012])xy\0"
    String: "grub_cmd: regexp --set comp ([012])x  xy \0"
    String: "grub_cmd: set incd=exceeded\0"
    String: "grub_cmd: maskverify ([012])xx\0"
    String: "grub_cmd: regexp --set 1:incd  xx(.) 0xx1xx2xx3xx4\0"
    String: "grub_cmd: maskverify =(.)\0"
    String: "grub_cmd: set autoretry= \0"
    String: "grub_cmd: save_env autoretry\0"
    String: "grub_cmd: [ 2]\0"
    String: "grub_cmd: insmod part_gpt\0"
    String: "grub_cmd: insmod ext2\0"
    String: "grub_cmd: search --no-floppy --fs-uuid --set=root ed836c32-61ef-4152-ae28-4d62f01b84cd\0"
    String: "grub_cmd: linux /boot/vmlinuz-6.12.94+deb13-amd64 root=UUID=ed836c32-61ef-4152-ae28-4d62f01b84cd ro quiet\0"
    String: "grub_cmd: initrd /boot\0"
``` 

    Without the first maskverify command (which activates the mechanism, see below):
    
```    
    String: "grub_cmd: set comp=\0"
    String: "grub_cmd: maskverify ([012])xy\0"
    String: "grub_cmd: regexp --set comp ([012])x 2xy \0"
    String: "grub_cmd: set incd=exceeded\0"
    String: "grub_cmd: maskverify ([012])xx\0"
    String: "grub_cmd: regexp --set 1:incd 2xx(.) 0xx1xx2xx3xx4\0"
    String: "grub_cmd: maskverify =(.)\0"
    String: "grub_cmd: set autoretry=3\0"
    String: "grub_cmd: save_env autoretry\0"
    String: "grub_cmd: [ 2]\0"
    String: "grub_cmd: insmod part_gpt\0"
    String: "grub_cmd: insmod ext2\0"
    String: "grub_cmd: search --no-floppy --fs-uuid --set=root ed836c32-61ef-4152-ae28-4d62f01b84cd\0"
    String: "grub_cmd: linux /boot/vmlinuz-6.12.94+deb13-amd64 root=UUID=ed836c32-61ef-4152-ae28-4d62f01b84cd ro quiet\0"
    String: "grub_cmd: initrd /boot/initrd.img-6.12.94+deb13-amd64\0"
    String: "grub_cmd: boot\0"
```

    As can be seen, in the two lines with regexp, that test and increment the autoretry variable, 
    in the second case the variable value shows up, in the first it does not. 
    Hence, with the maskverify command in effect, the registered lines are identical for values of 0,1, or 2 of the variable. 
    Any other value would be registered and hence result in a different PCR value.
    So the pattern used in maskverify defines precisely the values that are to be treated equally. 

    The maskverify command without parameter activates the mechanism. 

    grub2 uses a list of verifiers. Each verifier modules registers during initialization in this list, and the verifiers are than invoked by
    grub2 when executing a command or file. 
    The maskverifier does not register in the list during initialization. 
    When invoked without parameter it searches the list of registered verifiers for the verifier named "tpm", and removes it from the list, and registers itself.
    It maintains a pointer to the original verifier however, and for every invocation of the string verification command it checks whether a pattern is present, and if so 
    the masking is applied and the original TPM-verifier invoked. For all other verifier calls the original verifier is called directly. 
 
    Each pattern is applied only once, so it applies only to the subsequent command line.
    There is an optional test command 
    maskverifytest that reports which verifiers are registered and whether the original tpm verifier was found.

    




