//! case: s21_4_9910
//! doc: spec
//! section: 21.4
//! title: a DictionaryEntry<string, int> element into a DictionaryEntry<string, long>
//!   annotation is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: reject
//! diagnostic: implicitly convertible
//! issue: 9924
module Conf;
// trace: a Dictionary<string, int> yields DictionaryEntry<string, int> (stdlib 4.8); no section 5.1
// trace: conversion relates two instantiations of a record

public class Program
  public static method Main()
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    for var e: DictionaryEntry<string, long> in d do
      Console.WriteLine(e.Key);
    end;
  end Main;
end Program;
