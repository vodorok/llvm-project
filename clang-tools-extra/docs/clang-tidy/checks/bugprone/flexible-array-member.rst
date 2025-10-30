.. title:: clang-tidy - bugprone-flexible-array-member

bugprone-flexible-array-member
==============================

Detects patterns that trigger undefined behaviour when working with
`flexible array members <https://en.cppreference.com/w/c/language/flexible_array_member>`_.
The check warns when a flexible array member is accessed on an object that lives
on the stack, because there is no storage for the trailing elements, and when
such objects are copied by assignment, which only copies the fixed header.

The following example exhibits both problems:

.. code-block:: c

  struct flex_array {
    size_t count;
    int data[];
  };

  void bad(void) {
    struct flex_array local;      // no space for ``data`` elements
    local.data[0] = 42;           // warning: stack-allocated access

    struct flex_array other;
    other = local;                // warning: copy drops flexible elements
  }

To construct and copy flexible-array objects safely, allocate storage that
includes the elements and only copy the dynamic portion explicitly:

.. code-block:: c

  void good(size_t n) {
    struct flex_array *ptr = malloc(sizeof(struct flex_array)
                                    + sizeof(int) * n);
    if (!ptr)
      return;

    ptr->count = n;
    // populate ptr->data[0..n)

    struct flex_array *other = malloc(sizeof(struct flex_array)
                                      + sizeof(int) * n);
    if (!other)
      return;

    memcpy(other, ptr,
           sizeof(struct flex_array) + sizeof(int) * ptr->count);
  }

Options
-------

This check has no options.
