//! case: s13_7_7952
//! doc: spec
//! section: 13.7
//! title: an internal type argument in the interface list of a public class is rejected
//! rule: The same holds for the interfaces that a record, an enum or a choice implements and
//!   that an interface extends, for the type arguments written in such a list, and for the
//!   types named in the type's own `where` clauses.
//! cites: 13.7
//! expect: reject
//! diagnostic: visible
//! issue: 11613
module Conf;

class Hidden
end Hidden;

interface IHidden
  method Go(): int;
end IHidden;

public interface ITake<T>
  method Take(n: int): int;
end ITake;

public class Sink: ITake<Hidden>
  public method Take(n: int): int => n;
end Sink;
