//! case: l4_8604
//! doc: stdlib
//! section: 4
//! title: a borrowing collection over a class element is not sendable
//! rule: A borrowing collection (`Array<T>`, `LinkedList<T>`, `Set<T>`,
//!   `Stack<T>`, `Queue<T>`, `Dictionary<K, V>`, `SortedDictionary<K, V>`,
//!   `SortedSet<T>`) is sendable iff its element category (spec §41.1) is
//!   sendable-value, `string` or `Type` — copy and shared-immutable slots; for
//!   the maps, the key's and the value's categories both. At class elements a
//!   borrowing collection carries borrows and is not sendable.
//! cites: 4, 41.1, 30.14
//! expect: reject
//! diagnostic: sendable
//! notes: rvm-minimax-F review, batch A (#10982) — the must-still-refuse arm
//!   of the element-kind list: a class element is a borrow of an origin-domain
//!   object, so the collection carries borrows and is not sendable.
module Conf;
import System;
import System.Collections;
public class Klass
  public constructor()
  end constructor;
end Klass;
public class Chk<T> where T: sendable
  public static method Ok(): int => 7;
end Chk;
public class Program
  public static method Main(): int
    using var a := new Array<Klass>();
    Console.WriteLine(Chk<Array<Klass>>.Ok());
    return 0;
  end Main;
end Program;
