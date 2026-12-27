//! case: s13_7_7955
//! doc: spec
//! section: 13.7
//! title: a local record in a public method may have a field of an internal type
//! rule: A local type (§21.10) has no visibility, and neither rule reaches it: no signature
//!   outside the body can name it.
//! cites: 13.7, 21.10
//! expect: quiet
//! issue: 11613
module Conf;

class Hidden
end Hidden;

interface IHidden
  method Go(): int;
end IHidden;

public class Desk
  public method Work(n: int): int
    record Note(h: Hidden?, n: int);
    var a := new Note(null, n);
    return a.n;
  end Work;
end Desk;
