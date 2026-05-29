# Zephyr k_pipe_read from ISR

Demonstrate potential issue when using k_pipe_read from an interrupt
context.

## How to build
```
west init -m <path_to_git_repo> my-workspace
cd my-workspace
west update
cd pipe
west build -b nucleo_g474re app/ --build-dir ../build -- -DDTC_OVERLAY_FILE=nucleo_g474re.overlay
west flash --build-dir ../build/
```

The example also works with a different board, the `nucleo_f767zi`. Please use the appropriate overlay-file from the `app` directory.

## Description of demonstrator application.

### k_pipe_read in ISR

From an interrupt context, k_pipe_read is called.
Certainly, K_NO_WAIT is used (no blocking in interrupt context).
It is important, that the pipe is read when it is empty!

It is not important who fills the pipe. Therefore its done in the ISR as
well. This pipe instance is accessed only from the ISR.

In this test application, a Zephyr's counter is used to generate an
interrupt context. The issue was originally observed in an UART IRQ
handler.

### k_pipe_read from application's thread

An application's thread (the main thread) is calling k_pipe_read as well.
But on a different pipe instance!.
It is important, that this thread blocks on the read (because it is
requesting more bytes than available).

To keep the experiment running, a second thread (the feeder thread) is
periodically pushing data into the main-thread's pipe.

## Assumed origin of the problem

When the ISR is called, the current thread stored in the _current variable
is not changed. The Zephyr API call k_pipe_read may use the _current.swap
pointer for the data to return (the data buffer, in case of h_pipe_read).
in other words, the ISR "borrows" the threads API-return-data-pointer.

A problem occurs, when the current thread is currently using its
API-return-data-pointer for a Zephyr API call. And gets interrupted by the
ISR half-way. Upon the return of the thread's api call the
return-data-pointer was overwritten with an address on the interrupt stack.

## How to observe

The hard-fault-handler prints the fault message and stops the controller.

The ISR is blinking the LED at 5 Hz. When it stops blinking, the ISR is
not executed (anymore).

The main thread is `printk`ing messages.

A typical output looks like:

```
*** Booting Zephyr OS build v4.3.0 ***
booting...
running...
***** MPU FAULT *****
  Data Access Violation
  MMFAR Address: 0x0
r0/a1:  0x00000000  r1/a2:  0x20000fc5  r2/a3:  0x20000fc5
r3/a4:  0xffffffff r12/ip:  0x00000055 r14/lr:  0x0800954d
 xpsr:  0x81000000
s[ 0]:  0x00000055  s[ 1]:  0x0800516b  s[ 2]:  0x08004954  s[ 3]:  0x61000000
s[ 4]:  0x00000000  s[ 5]:  0x00000000  s[ 6]:  0x00000000  s[ 7]:  0x00000000
s[ 8]:  0x00000000  s[ 9]:  0xe000ed00  s[10]:  0x20000408  s[11]:  0x00000000
s[12]:  0x00000055  s[13]:  0x08005637  s[14]:  0x08004954  s[15]:  0x61000000
fpscr:  0x00000000
Faulting instruction address (r15/pc): 0x08009726
```

Observed time to fault is about 10 seconds.
Depending on the settings in the application.

## Is k_pipe_read even allowed in an ISR?

I have not found a clear statement whether k_pipe_read (with K_NO_WAIT)
might be called in an ISR, neither for nor against.

The chat bot on https://docs.zephyrproject.org/latest/ answered:

__can k_pipe_read be called in an interrupt context?__

    Yes, k_pipe_read() can be called from an interrupt context, but only
    when using K_NO_WAIT as the timeout argument. [Data Passing]

    From the kernel data passing table, pipes support ISR receive only when
    K_NO_WAIT is passed as the timeout.
    If you pass any blocking timeout (e.g., K_FOREVER or K_MSEC(...)), the
    call would attempt to sleep/pend the current context, which is not 
    allowed in an ISR.

    Looking at the implementation, the wait_for() function inside 
    k_pipe_read() will return -EAGAIN immediately if K_NO_WAIT is detected,
    ensuring no blocking occurs. [pipe.c]

    In summary:

    ✅ k_pipe_read(&pipe, data, len, K_NO_WAIT) — safe from ISR context

    ❌ k_pipe_read(&pipe, data, len, K_FOREVER) or any non-zero timeout — 
       not safe from ISR context
