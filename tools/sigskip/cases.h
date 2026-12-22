// The instructions of tools/sigskip/test.cpp: text, register that a skipped
// load leaves alone (its number in reg_name, -1: none)
#if defined(__x86_64__)
FN(0, "movzbl (%rdi),%eax")
FN(1, "movzwl 6(%rdi),%edx")
FN(2, "movsbl (%rdi,%r10),%ecx")
FN(3, "movswl 0x200(%rdi),%r9d")
FN(4, "movslq 4(%rdi),%rax")
FN(5, "movb (%rdi),%dl")
FN(6, "movb (%rdi),%ch")
FN(7, "movb (%rdi),%r11b")
FN(8, "movw (%rdi),%bx")
FN(9, "movw (%rdi),%r13w")
FN(10, "movl (%rdi),%esi")
FN(11, "movl (%rdi),%r15d")
FN(12, "movq (%rdi),%r15")
FN(13, "movq 8(%rdi,%r10,8),%r14")
FN(14, "movb %al,(%rdi)")
FN(15, "movw %r8w,2(%rdi)")
FN(16, "movl %eax,(%rdi)")
FN(17, "movq %r15,0x100(%rdi)")
FN(18, "movb $1,(%rdi)")
FN(19, "movw $0x1234,(%rdi)")
FN(20, "movl $0x12345678,8(%rdi)")
FN(21, "movq $0x12345678,8(%rdi,%r10)")
FN(22, "addl %eax,(%rdi)")
FN(23, "addb %al,(%rdi)")
FN(24, "addq (%rdi),%rax")
FN(25, "orl %eax,(%rdi)")
FN(26, "andw %ax,(%rdi)")
FN(27, "subl $5,(%rdi)")
FN(28, "xorl $0x12345,(%rdi)")
FN(29, "andw $0x1234,(%rdi)")
FN(30, "cmpb $3,(%rdi)")
FN(31, "cmpq (%rdi),%rax")
FN(32, "incl (%rdi)")
FN(33, "decb (%rdi)")
FN(34, "negl (%rdi)")
FN(35, "notq (%rdi)")
FN(36, "testb $1,(%rdi)")
FN(37, "testl $0x100,(%rdi)")
FN(38, "testw $0x100,(%rdi)")
FN(39, "testl %eax,(%rdi)")
FN(40, "shll $3,(%rdi)")
FN(41, "rolw $8,(%rdi)")
FN(42, "shrl %cl,(%rdi)")
FN(43, "sarl (%rdi)")
FN(44, "lock xaddl %eax,(%rdi)")
FN(45, "xchgl %eax,(%rdi)")
FN(46, "btsl $3,(%rdi)")
FN(47, "imull $7,(%rdi),%eax")
FN(48, "imull $0x700,(%rdi),%eax")
FN(49, "sete (%rdi)")
FN(50, "movups (%rdi),%xmm0")
FN(51, "movaps (%rdi),%xmm9")
FN(52, "movdqa (%rdi),%xmm1")
FN(53, "movdqu 32(%rdi,%r10),%xmm2")
FN(54, "movups %xmm0,(%rdi)")
FN(55, "movaps %xmm8,16(%rdi)")
FN(56, "movdqu %xmm2,(%rdi)")
FN(57, "movntps %xmm2,(%rdi)")
FN(58, "movss (%rdi),%xmm0")
FN(59, "movsd (%rdi),%xmm3")
FN(60, "movss %xmm0,(%rdi)")
FN(61, "movsd %xmm3,8(%rdi)")
FN(62, "movd (%rdi),%xmm3")
FN(63, "movq (%rdi),%xmm3")
FN(64, "movd %xmm3,(%rdi)")
FN(65, "movq %xmm3,(%rdi)")
FN(66, "addps (%rdi),%xmm0")
FN(67, "paddd (%rdi),%xmm0")
FN(68, "pshufd $27,(%rdi),%xmm0")
FN(69, "shufps $27,(%rdi),%xmm0")
FN(70, "pxor (%rdi),%xmm0")
FN(71, "cvtss2sd (%rdi),%xmm0")
FN(72, "cmpps $1,(%rdi),%xmm0")
FN(73, "pshufb (%rdi),%xmm0")
FN(74, "palignr $4,(%rdi),%xmm0")
FN(75, "pmovzxbw (%rdi),%xmm0")
FN(76, "pinsrw $1,(%rdi),%xmm0")
static const test_t tests[] = {
	{ "movzbl (%rdi),%eax", f0, -1 },
	{ "movzwl 6(%rdi),%edx", f1, -1 },
	{ "movsbl (%rdi,%r10),%ecx", f2, -1 },
	{ "movswl 0x200(%rdi),%r9d", f3, -1 },
	{ "movslq 4(%rdi),%rax", f4, -1 },
	{ "movb (%rdi),%dl", f5, -1 },
	{ "movb (%rdi),%ch", f6, -1 },
	{ "movb (%rdi),%r11b", f7, -1 },
	{ "movw (%rdi),%bx", f8, -1 },
	{ "movw (%rdi),%r13w", f9, -1 },
	{ "movl (%rdi),%esi", f10, -1 },
	{ "movl (%rdi),%r15d", f11, -1 },
	{ "movq (%rdi),%r15", f12, -1 },
	{ "movq 8(%rdi,%r10,8),%r14", f13, -1 },
	{ "movb %al,(%rdi)", f14, -1 },
	{ "movw %r8w,2(%rdi)", f15, -1 },
	{ "movl %eax,(%rdi)", f16, -1 },
	{ "movq %r15,0x100(%rdi)", f17, -1 },
	{ "movb $1,(%rdi)", f18, -1 },
	{ "movw $0x1234,(%rdi)", f19, -1 },
	{ "movl $0x12345678,8(%rdi)", f20, -1 },
	{ "movq $0x12345678,8(%rdi,%r10)", f21, -1 },
	{ "addl %eax,(%rdi)", f22, -1 },
	{ "addb %al,(%rdi)", f23, -1 },
	{ "addq (%rdi),%rax", f24, -1 },
	{ "orl %eax,(%rdi)", f25, -1 },
	{ "andw %ax,(%rdi)", f26, -1 },
	{ "subl $5,(%rdi)", f27, -1 },
	{ "xorl $0x12345,(%rdi)", f28, -1 },
	{ "andw $0x1234,(%rdi)", f29, -1 },
	{ "cmpb $3,(%rdi)", f30, -1 },
	{ "cmpq (%rdi),%rax", f31, -1 },
	{ "incl (%rdi)", f32, -1 },
	{ "decb (%rdi)", f33, -1 },
	{ "negl (%rdi)", f34, -1 },
	{ "notq (%rdi)", f35, -1 },
	{ "testb $1,(%rdi)", f36, -1 },
	{ "testl $0x100,(%rdi)", f37, -1 },
	{ "testw $0x100,(%rdi)", f38, -1 },
	{ "testl %eax,(%rdi)", f39, -1 },
	{ "shll $3,(%rdi)", f40, -1 },
	{ "rolw $8,(%rdi)", f41, -1 },
	{ "shrl %cl,(%rdi)", f42, -1 },
	{ "sarl (%rdi)", f43, -1 },
	{ "lock xaddl %eax,(%rdi)", f44, 0 },
	{ "xchgl %eax,(%rdi)", f45, 0 },
	{ "btsl $3,(%rdi)", f46, -1 },
	{ "imull $7,(%rdi),%eax", f47, 0 },
	{ "imull $0x700,(%rdi),%eax", f48, 0 },
	{ "sete (%rdi)", f49, -1 },
	{ "movups (%rdi),%xmm0", f50, -1 },
	{ "movaps (%rdi),%xmm9", f51, -1 },
	{ "movdqa (%rdi),%xmm1", f52, -1 },
	{ "movdqu 32(%rdi,%r10),%xmm2", f53, -1 },
	{ "movups %xmm0,(%rdi)", f54, -1 },
	{ "movaps %xmm8,16(%rdi)", f55, -1 },
	{ "movdqu %xmm2,(%rdi)", f56, -1 },
	{ "movntps %xmm2,(%rdi)", f57, -1 },
	{ "movss (%rdi),%xmm0", f58, -1 },
	{ "movsd (%rdi),%xmm3", f59, -1 },
	{ "movss %xmm0,(%rdi)", f60, -1 },
	{ "movsd %xmm3,8(%rdi)", f61, -1 },
	{ "movd (%rdi),%xmm3", f62, -1 },
	{ "movq (%rdi),%xmm3", f63, -1 },
	{ "movd %xmm3,(%rdi)", f64, -1 },
	{ "movq %xmm3,(%rdi)", f65, -1 },
	{ "addps (%rdi),%xmm0", f66, -1 },
	{ "paddd (%rdi),%xmm0", f67, -1 },
	{ "pshufd $27,(%rdi),%xmm0", f68, -1 },
	{ "shufps $27,(%rdi),%xmm0", f69, -1 },
	{ "pxor (%rdi),%xmm0", f70, -1 },
	{ "cvtss2sd (%rdi),%xmm0", f71, -1 },
	{ "cmpps $1,(%rdi),%xmm0", f72, -1 },
	{ "pshufb (%rdi),%xmm0", f73, -1 },
	{ "palignr $4,(%rdi),%xmm0", f74, -1 },
	{ "pmovzxbw (%rdi),%xmm0", f75, -1 },
	{ "pinsrw $1,(%rdi),%xmm0", f76, -1 },
};
#elif defined(__aarch64__)
FN(0, "ldrb w1,[x0]")
FN(1, "ldrb w1,[x0],#1")
FN(2, "ldrb w1,[x0,#1]!")
FN(3, "ldrh w2,[x0,#6]")
FN(4, "ldrh w2,[x0],#-2")
FN(5, "ldrsb w3,[x0]")
FN(6, "ldrsb x3,[x0]")
FN(7, "ldrsh w3,[x0,x10]")
FN(8, "ldrsw x4,[x0,#8]")
FN(9, "ldrsw x4,[x0],#4")
FN(10, "ldr w5,[x0]")
FN(11, "ldr x6,[x0,#128]")
FN(12, "ldr w5,[x0,x10,lsl #2]")
FN(13, "ldur w5,[x0,#-3]")
FN(14, "ldr x6,[x0],#255")
FN(15, "ldr x6,[x0,#-256]!")
FN(16, "ldr wzr,[x0]")
FN(17, "strb w1,[x0]")
FN(18, "strb w1,[x0],#1")
FN(19, "strh w2,[x0,#-2]!")
FN(20, "str w5,[x0]")
FN(21, "str x6,[x0],#8")
FN(22, "str x6,[x0,x10]")
FN(23, "str xzr,[x0],#8")
FN(24, "stur x6,[x0,#-8]")
FN(25, "ldp x1,x2,[x0]")
FN(26, "ldp x1,x2,[x0],#16")
FN(27, "ldp w1,w2,[x0,#-8]!")
FN(28, "ldp x3,x4,[x0,#-64]!")
FN(29, "ldpsw x3,x4,[x0],#8")
FN(30, "ldnp x3,x4,[x0]")
FN(31, "ldp xzr,x4,[x0]")
FN(32, "stp x1,x2,[x0]")
FN(33, "stp x1,x2,[x0],#16")
FN(34, "stp w1,w2,[x0,#8]!")
FN(35, "stp x1,x2,[x0,#-512]!")
FN(36, "stp x1,x2,[x0],#504")
FN(37, "ldr q0,[x0]")
FN(38, "ldr q0,[x0],#16")
FN(39, "ldr d0,[x0,#8]!")
FN(40, "ldr s0,[x0]")
FN(41, "str q0,[x0],#16")
FN(42, "str d1,[x0]")
FN(43, "str s1,[x0],#-4")
FN(44, "ldp q0,q1,[x0]")
FN(45, "ldp q0,q1,[x0],#32")
FN(46, "ldp d0,d1,[x0,#-16]!")
FN(47, "ldp s0,s1,[x0],#8")
FN(48, "stp q0,q1,[x0],#64")
FN(49, "stp q0,q1,[x0,#-32]!")
FN(50, "ldtr w5,[x0]")
FN(51, "sttr w5,[x0,#4]")
static const test_t tests[] = {
	{ "ldrb w1,[x0]", f0, -1 },
	{ "ldrb w1,[x0],#1", f1, -1 },
	{ "ldrb w1,[x0,#1]!", f2, -1 },
	{ "ldrh w2,[x0,#6]", f3, -1 },
	{ "ldrh w2,[x0],#-2", f4, -1 },
	{ "ldrsb w3,[x0]", f5, -1 },
	{ "ldrsb x3,[x0]", f6, -1 },
	{ "ldrsh w3,[x0,x10]", f7, -1 },
	{ "ldrsw x4,[x0,#8]", f8, -1 },
	{ "ldrsw x4,[x0],#4", f9, -1 },
	{ "ldr w5,[x0]", f10, -1 },
	{ "ldr x6,[x0,#128]", f11, -1 },
	{ "ldr w5,[x0,x10,lsl #2]", f12, -1 },
	{ "ldur w5,[x0,#-3]", f13, -1 },
	{ "ldr x6,[x0],#255", f14, -1 },
	{ "ldr x6,[x0,#-256]!", f15, -1 },
	{ "ldr wzr,[x0]", f16, -1 },
	{ "strb w1,[x0]", f17, -1 },
	{ "strb w1,[x0],#1", f18, -1 },
	{ "strh w2,[x0,#-2]!", f19, -1 },
	{ "str w5,[x0]", f20, -1 },
	{ "str x6,[x0],#8", f21, -1 },
	{ "str x6,[x0,x10]", f22, -1 },
	{ "str xzr,[x0],#8", f23, -1 },
	{ "stur x6,[x0,#-8]", f24, -1 },
	{ "ldp x1,x2,[x0]", f25, -1 },
	{ "ldp x1,x2,[x0],#16", f26, -1 },
	{ "ldp w1,w2,[x0,#-8]!", f27, -1 },
	{ "ldp x3,x4,[x0,#-64]!", f28, -1 },
	{ "ldpsw x3,x4,[x0],#8", f29, -1 },
	{ "ldnp x3,x4,[x0]", f30, -1 },
	{ "ldp xzr,x4,[x0]", f31, -1 },
	{ "stp x1,x2,[x0]", f32, -1 },
	{ "stp x1,x2,[x0],#16", f33, -1 },
	{ "stp w1,w2,[x0,#8]!", f34, -1 },
	{ "stp x1,x2,[x0,#-512]!", f35, -1 },
	{ "stp x1,x2,[x0],#504", f36, -1 },
	{ "ldr q0,[x0]", f37, -1 },
	{ "ldr q0,[x0],#16", f38, -1 },
	{ "ldr d0,[x0,#8]!", f39, -1 },
	{ "ldr s0,[x0]", f40, -1 },
	{ "str q0,[x0],#16", f41, -1 },
	{ "str d1,[x0]", f42, -1 },
	{ "str s1,[x0],#-4", f43, -1 },
	{ "ldp q0,q1,[x0]", f44, -1 },
	{ "ldp q0,q1,[x0],#32", f45, -1 },
	{ "ldp d0,d1,[x0,#-16]!", f46, -1 },
	{ "ldp s0,s1,[x0],#8", f47, -1 },
	{ "stp q0,q1,[x0],#64", f48, -1 },
	{ "stp q0,q1,[x0,#-32]!", f49, -1 },
	{ "ldtr w5,[x0]", f50, -1 },
	{ "sttr w5,[x0,#4]", f51, -1 },
};
#endif
