//! case: l4_8603
//! doc: stdlib
//! section: 4
//! title: a borrowing collection over an inline-array element is sendable
//! rule: A borrowing collection (`Array<T>`, `LinkedList<T>`, `Set<T>`,
//!   `Stack<T>`, `Queue<T>`, `Dictionary<K, V>`, `SortedDictionary<K, V>`,
//!   `SortedSet<T>`) is sendable iff its element category (spec §41.1) is
//!   sendable-value, `string` or `Type` — copy and shared-immutable slots;
//!   for the maps, the key's and the value's categories both. … an inline
//!   array (§15.1) iff its element type is sendable
//! cites: 4, 41.1, 30.14, 15.1
//! expect: run
//! output: 7
//! notes: rvm-minimax-F review, batch A (#10982), the element-kind list. The
//!   element is an inline array of a sendable value type, so the element's
//!   category is sendable-value.
module Conf;
import System;
import System.Collections;
public class Chk<T> where T: sendable
  public static method Ok(): int => 7;
end Chk;
public class Program
  public static method Main(): int
    using var a := new Array<[2]int>();
    Console.WriteLine(Chk<Array<[2]int>>.Ok());
    return 0;
  end Main;
end Program;
