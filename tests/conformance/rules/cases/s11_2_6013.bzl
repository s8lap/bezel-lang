//! case: s11_2_6013
//! doc: spec
//! section: 11.2
//! title: an implementation may not narrow a declaration-less built-in parameter from T? back to T
//! rule: Nullability
//!   widening on parameters. An implementation may declare a parameter as
//!   `T?` where the interface requires `T` (the implementation accepts more
//!   inputs than the interface promises to pass). The reverse — interface
//!   `T?`, implementation `T` — is rejected, because the implementation would
//!   refuse a `null` the interface promised to accept.
//! cites: 11.2
//! expect: reject
//! diagnostic: nullability widening
//! issue: 6012
//! notes: The
//!   reverse direction of s11_2_6012 (the issue's own program, #6012): the
//!   widening is one way only. The accepting twin of this case is s11_2_6012.

module Conf;

import System.Threading;

public interface I
  method Show(m: Mutex?): int;
end I;

public class Impl: I
  public method Show(m: Mutex): int
    Console.WriteLine(m <> null);
    return 1;
  end Show;
end Impl;
