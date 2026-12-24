//! case: s11_2_6012
//! doc: spec
//! section: 11.2
//! title: an implementation may widen a declaration-less built-in parameter from T to T?
//! rule: Nullability
//!   widening on parameters. An implementation may declare a parameter as
//!   `T?` where the interface requires `T` (the implementation accepts more
//!   inputs than the interface promises to pass).
//! cites: 11.2
//! expect: accept
//! issue: 6012
//! notes: The
//!   issue's own program (#6012): the false reject named a declaration-less
//!   built-in class — `Mutex` against `Mutex?` — while user classes and
//!   `string` widened correctly. The reverse direction (the narrowing) is
//!   s11_2_6013. `import System.Threading;` is required to name `Mutex`
//!   (§2.3's note), so it is here; without it the case would have a second
//!   error ground.

module Conf;

import System.Threading;

public interface I
  method Show(m: Mutex): int;
end I;

public class Impl: I
  public method Show(m: Mutex?): int
    Console.WriteLine(m <> null);
    return 1;
  end Show;
end Impl;
