.global _start
.text
_start:
    mov $37, %edi
    mov $60, %eax
    syscall
