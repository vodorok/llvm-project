// RUN: %check_clang_tidy %s bugprone-flexible-array-member %t

#include <stddef.h>
#include <stdlib.h>

struct flex_array_struct {
  size_t num;
  int data[]; // Flexible array member
};

void func(void) {
  struct flex_array_struct flex_struct; // Stack allocation
  size_t array_size = 4;

  /* Initialize structure */
  flex_struct.num = array_size;

  for (size_t i = 0; i < array_size; ++i) {
    flex_struct.data[i] = 0; // CHECK-MESSAGES: [[@LINE]]:5: warning: flexible array member 'flex_array_struct.data' accessed on stack-allocated instance 'flex_struct'; this is undefined behavior
  }
}

// CHECK: flexible array member declared here

void func_ok(void) {
  struct flex_array_struct *flex_struct;
  size_t array_size = 4;

  flex_struct = static_cast<struct flex_array_struct *>(
      malloc(sizeof(struct flex_array_struct) + sizeof(int) * array_size));
  if (!flex_struct)
    return;

  flex_struct->num = array_size;

  for (size_t i = 0; i < array_size; ++i)
    flex_struct->data[i] = 0;

  free(flex_struct);
}
