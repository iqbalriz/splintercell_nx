/* sc_shims.c -- the bionic symbols libschp.so imports that the runtime
 * has no shim for, or needs to be served differently. MIT.
 *
 *   __dso_handle   the module's handle for __cxa_atexit (only its address is
 *                  used: the destructors registered with it never run here)
 */

void *b___dso_handle = &b___dso_handle;
