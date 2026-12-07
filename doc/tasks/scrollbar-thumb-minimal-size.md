# Scrollbar thumb always minimal size

The scrollbar's thumb is always the minimal size, rather than match the virtual height.

Code probably isn't using `SetScrollInfo()`, which needs to be used to properly set thumb size.
