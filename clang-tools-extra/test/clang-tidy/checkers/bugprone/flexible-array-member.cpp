// RUN: %check_clang_tidy %s bugprone-flexible-array-member %t

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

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

void func_copy(struct flex_array_struct *struct_a,
               struct flex_array_struct *struct_b) {
  *struct_b = *struct_a; // CHECK-MESSAGES: [[@LINE]]:13: warning: copying object of type 'flex_array_struct' by assignment ignores the flexible array member; the trailing contents are not copied
}

void func_memcpy(struct flex_array_struct *struct_a,
                 struct flex_array_struct *struct_b) {
  if (struct_a->num > struct_b->num)
    return;
  memcpy(struct_b, struct_a,
         sizeof(struct flex_array_struct) + sizeof(int) * struct_a->num);
}

void func_auto_copy(struct flex_array_struct *struct_a,
                    struct flex_array_struct *struct_b) {
  auto *target = struct_b;
  auto *source = struct_a;
  *target = *source; // CHECK-MESSAGES: [[@LINE]]:11: warning: copying object of type 'flex_array_struct' by assignment ignores the flexible array member; the trailing contents are not copied
}

void func_conditional_copy(struct flex_array_struct *struct_a,
                           struct flex_array_struct *struct_b,
                           struct flex_array_struct *struct_c) {
  (*(struct_a->num ? struct_b : struct_c)) =
      *struct_a; // CHECK-MESSAGES: [[@LINE-1]]:44: warning: copying object of type 'flex_array_struct' by assignment ignores the flexible array member; the trailing contents are not copied
}

struct fixed_array_struct {
  size_t num;
  int data[4];
};

void func_fixed_copy(struct fixed_array_struct *struct_a,
                     struct fixed_array_struct *struct_b) {
  *struct_b = *struct_a;
}

void func_header_only_copy(struct flex_array_struct *struct_a,
                           struct flex_array_struct *struct_b) {
  memcpy(struct_b, struct_a, sizeof(struct flex_array_struct));
}
