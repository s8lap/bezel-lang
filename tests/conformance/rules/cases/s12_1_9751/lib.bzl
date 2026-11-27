module LibV;

public record Tag(n: string);

public class Base
  public virtual method M(a: Tag): Tag => new Tag("base");

  public method Plain(a: Tag): int => a.n.Length;
end Base;

public class Mid: Base
  public sealed override method M(a: Tag): Tag => new Tag("mid");
end Mid;

public class Open: Base
  public override method M(a: Tag): Tag => new Tag("open");
end Open;
