//! case: l4_8601
//! doc: stdlib
//! section: 4
//! title: a borrowing collection over an enum element is sendable
//! rule: A borrowing collection (`Array<T>`, `LinkedList<T>`, `Set<T>`,
//!   `Stack<T>`, `Queue<T>`, `Dictionary<K, V>`, `SortedDictionary<K, V>`,
//!   `SortedSet<T>`) is sendable iff its element category (spec §41.1) is
//!   sendable-value, `string` or `Type` — copy and shared-immutable slots;
//!   for the maps, the key's and the value's categories both. … All
//!   primitives and enums are sendable
//! cites: 4, 41.1, 30.14
//! expect: run
//! output: 7
//! notes: rvm-minimax-F review, batch A (#10982), the element-kind list. The
//!   element's category is sendable-value, so the collection is sendable and
//!   the instantiation satisfies `where T: sendable`.
module Conf;
import System;
import System.Collections;
public enum Col
  Red, Green;
end Col;
public class Chk<T> where T: sendable
  public static method Ok(): int => 7;
end Chk;
public class Program
  public static method Main(): int
    using var a: Array<Col> := [Col.Red];
    Console.WriteLine(Chk<Array<Col>>.Ok());
    return 0;
  end Main;
end Program;
