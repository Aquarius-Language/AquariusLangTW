using System.Collections.Generic;
using System.Linq;
using System.Text;
using AquariusLang.token;

namespace AquariusLang.ast {
    /// <summary>
/// The base Node interface.
/// </summary>
/// <summary>A node made from one token of its own (a keyword, an operator, a literal), whose range errors fall back on.</summary>
public interface ITokenNode {
    Token Token { get; }
}

public interface INode {
    string TokenLiteral();  // Returns the literal value of the token it’s associated with. TokenLiteral() will be used only for debugging and testing.
    string String(); // This is for easier printing debugging.
}

/// <summary>
/// All statement nodes implement this.
///
///     statementNode() and expressionNode() are not strictly necessary but help us by guiding the
/// compiler and possibly causing it to throw errors when we use a Statement where an Expression
/// should’ve been used, and vice versa.
///
/// Statement doesn't produce value. e.g. let x = 5 doesn't produce a value.
/// </summary>
public interface IStatement : INode {
    void StatementNode();
}

/// <summary>
/// All expression nodes implement this.
///
/// Expression produces value.
/// </summary>
public interface IExpression : INode {
    void ExpressionNode();
}

/*
 * Statements below.
 */

/// <summary>
///     Let statement should have Three fields: one for the identifier, one for
/// the expression that produces the value in the let statement (Every expression
/// is valid after the equal sign: let x = 5 * 5 is as valid as let y = add(2, 2) * 5 / 10;)
/// , and one for the token.
/// </summary>
public class LetStatement : IStatement, ITokenNode {
    private Token token; // the token.LET token
    private Identifier name;
    private IExpression value; // The expression that produces the value.

    public LetStatement(Token token) {
        this.token = token;
    }

    public LetStatement(Token token, Identifier name, IExpression value) {
        this.token = token;
        this.name = name;
        this.value = value;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        StringBuilder builder = new StringBuilder();
        builder
            .Append('(')
            .Append(TokenLiteral())
            .Append(' ')
            .Append(name.Declared())
            .Append(Alias == null ? "" : ", " + Alias.String())
            .Append(" = ");
        
        if (value != null) {
            builder.Append(value.String());
        }

        builder.Append(")");

        return builder.ToString();
    }

    public void StatementNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public Identifier Name {
        get => name;
        set => name = value;
    }

    /// <summary>Optional second public name for the same function value.</summary>
    public Identifier? Alias { get; set; }

    /// <summary>A constant (<c>常數</c> / <c>const</c>): the binding is assigned once, here, and never written again.</summary>
    public bool Constant { get; set; }

    /// <summary>Marked <c>匯出</c> / <c>export</c> for native library outputs; null otherwise.</summary>
    public ExportMark? Export { get; set; }

    public IExpression Value {
        get => value;
        set => this.value = value;
    }
}

public class ReturnStatement : IStatement, ITokenNode {
    private Token token;
    private IExpression returnValue;

    public ReturnStatement(Token token) {
        this.token = token;
    }

    public ReturnStatement(Token token, IExpression returnValue) {
        this.token = token;
        this.returnValue = returnValue;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        StringBuilder builder = new StringBuilder();

        builder.Append('(' + TokenLiteral() + " ");
        if (returnValue != null) {
            builder.Append(returnValue.String());
        }

        builder.Append(")");

        return builder.ToString();
    }

    public void StatementNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public IExpression ReturnValue {
        get => returnValue;
        set => returnValue = value;
    }
}

/// <summary><c>繼續;</c> / <c>continue;</c>: start the innermost loop's next iteration (its update part runs first).</summary>
public sealed class ContinueStatement : IStatement, ITokenNode {
    public Token Token { get; }
    public ContinueStatement(Token token) { Token = token; }
    public string TokenLiteral() => Token.Literal;
    public void StatementNode() { }
    public string String() => "(" + Token.Literal + ")";
}

public class BreakStatement : IStatement, ITokenNode {
    private Token token;

    public BreakStatement(Token token) {
        this.token = token;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        return '(' + token.Literal + ')';
    }

    public void StatementNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }
}


/// <summary>
/// let x = 5; // Let statement.
/// x + 10; // Expression statement.
/// </summary>
public class ExpressionStatement : IStatement, ITokenNode {
    private Token token;
    private IExpression expression;

    public ExpressionStatement(Token token) {
        this.token = token;
    }

    public ExpressionStatement(Token token, IExpression expression) {
        this.token = token;
        this.expression = expression;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        if (expression != null) {
            return expression.String();
        }

        return "";
    }

    public void StatementNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public IExpression Expression {
        get => expression;
        set => expression = value;
    }
}

public class BlockStatement : IStatement, ITokenNode {
    private Token token;
    private IStatement[] statements;

    public BlockStatement(Token token) {
        this.token = token;
    }

    public BlockStatement(Token token, IStatement[] statements) {
        this.token = token;
        this.statements = statements;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        StringBuilder builder = new StringBuilder();

        foreach (var statement in statements) {
            builder.Append(statement.String());
        }

        return builder.ToString();
    }

    public void StatementNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public IStatement[] Statements {
        get => statements;
        set => statements = value;
    }
}


/*
 * Expressions below.
 */

/// <summary>
///     But the identifier in a let statement doesn’t produce a value, right? So why is it an
/// Expression? It’s to keep things simple. Identifiers in other parts of a Monkey program do
/// produce values, e.g.: let x = valueProducingIdentifier;.
/// </summary>
public class Identifier : IExpression, ITokenNode {
    private Token token; // the token.IDENT token
    private string value;

    public Identifier(Token token, string value) {
        this.token = token;
        this.value = value;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public void ExpressionNode() {
    }
    
    public string String() {
        return value;
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public string Value {
        get => value;
        set => this.value = value;
    }

    /// <summary>The optional annotation of a declared name or parameter (<c>name: type</c>).</summary>
    public TypeAnnotation? Type { get; set; }

    /// <summary>The default value of a parameter or struct field (<c>size = 14</c>), used when a call or construction
    /// leaves it out; null when it has none.</summary>
    public IExpression? Default { get; set; }

    internal string Declared() => (Type == null ? value : value + ": " + Type.String()) + (Default == null ? "" : " = " + Default.String());
}

/// <summary><c>...陣列</c> / <c>...array</c> in an array literal: every element of the array, in order.</summary>
public sealed class SpreadElement : IExpression, ITokenNode {
    public Token Token { get; set; }
    public IExpression Value { get; set; }
    public SpreadElement(Token token, IExpression value) { Token = token; Value = value; }
    public string TokenLiteral() => Token.Literal;
    public void ExpressionNode() { }
    public string String() => "..." + Value?.String();
}

/// <summary><c>如果 (條件) 元素 否則 元素</c> / <c>if (condition) element else element</c> in an array literal: the first
/// element when the condition holds, else the second one or nothing.</summary>
public sealed class CollectionIf : IExpression, ITokenNode {
    public Token Token { get; set; }
    public IExpression Condition { get; set; } = null!;
    public IExpression Then { get; set; } = null!;
    public IExpression? Else { get; set; }
    public CollectionIf(Token token) { Token = token; }
    public string TokenLiteral() => Token.Literal;
    public void ExpressionNode() { }
    public string String() => $"if ({Condition?.String()}) {Then?.String()}" + (Else == null ? "" : " else " + Else.String());
}

/// <summary><c>迴圈 (變數 i = 0; i &lt; n; i++) 元素</c> / <c>for (var i = 0; i &lt; n; i++) element</c> in an array literal:
/// the element once per iteration. <see cref="Loop"/> is the loop with the element as its body's one statement, so every
/// pass over loops (scopes, types) sees it as a loop.</summary>
public sealed class CollectionFor : IExpression, ITokenNode {
    public Token Token { get; set; }
    public ForLoopLiteral Loop { get; set; } = null!;
    public IExpression Element { get; set; } = null!;
    public CollectionFor(Token token) { Token = token; }
    public string TokenLiteral() => Token.Literal;
    public void ExpressionNode() { }
    public string String() => $"for ({Loop?.DeclareStatement?.String()} {Loop?.ConditionalExpression?.String()}; {Loop?.ValueChangeStatement?.String()}) {Element?.String()}";
}

public class IncrementExpression : IExpression, ITokenNode {
    public Token Token { get; set; }
    public IExpression Operand { get; set; }
    public bool IsPrefix { get; set; }

    public IncrementExpression(Token token, IExpression operand, bool isPrefix) {
        Token = token;
        Operand = operand;
        IsPrefix = isPrefix;
    }

    public string TokenLiteral() => Token.Literal;
    public void ExpressionNode() { }
    public string String() => IsPrefix ? "(++" + Operand.String() + ")" : "(" + Operand.String() + "++)";
}

/// <summary>The null literal, <c>空值</c> / <c>null</c>: the value of a missing field, entry or array element.</summary>
public sealed class NullLiteral : IExpression, ITokenNode {
    public Token Token { get; }
    public NullLiteral(Token token) { Token = token; }
    public string TokenLiteral() => Token.Literal;
    public void ExpressionNode() { }
    public string String() => Token.Literal;
}

public class BooleanLiteral : IExpression, ITokenNode {
    private Token token;
    private bool value;

    public BooleanLiteral(Token token, bool value) {
        this.token = token;
        this.value = value;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        return token.Literal;
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public bool Value {
        get => value;
        set => this.value = value;
    }
}

public class IntegerLiteral : IExpression, ITokenNode {
    private Token token;
    private int value;

    public IntegerLiteral(Token token) {
        this.token = token;
    }

    public IntegerLiteral(Token token, int value) {
        this.token = token;
        this.value = value;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        return token.Literal;
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public int Value {
        get => value;
        set => this.value = value;
    }
}

public class FloatLiteral : IExpression, ITokenNode {
    private Token token;
    private float value;

    public FloatLiteral(Token token) {
        this.token = token;
    }

    public FloatLiteral(Token token, float value) {
        this.token = token;
        this.value = value;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        return token.Literal;
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public float Value {
        get => value;
        set => this.value = value;
    }
}

public class DoubleLiteral : IExpression, ITokenNode {
    private Token token;
    private double value;

    public DoubleLiteral(Token token) {
        this.token = token;
    }

    public DoubleLiteral(Token token, double value) {
        this.token = token;
        this.value = value;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        return token.Literal;
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public double Value {
        get => value;
        set => this.value = value;
    }
}

public class PrefixExpression : IExpression, ITokenNode {
    private Token token; // The prefix token, e.g. !
    private string _operator;
    private IExpression right;

    public PrefixExpression(Token token) {
        this.token = token;
    }

    public PrefixExpression(Token token, string _operator) {
        this.token = token;
        this._operator = _operator;
    }

    public PrefixExpression(Token token, string _operator, IExpression right) {
        this.token = token;
        this._operator = _operator;
        this.right = right;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        StringBuilder builder = new StringBuilder()
            .Append('(')
            .Append(_operator)
            .Append(right.String())
            .Append(')');
        return builder.ToString();
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public string Operator {
        get => _operator;
        set => _operator = value;
    }

    public IExpression Right {
        get => right;
        set => right = value;
    }
}

public class InfixExpression : IExpression, ITokenNode {
    private Token token; // The operator token, e.g. +
    private IExpression left;
    private string _operator;
    private IExpression right;

    public InfixExpression(Token token) {
        this.token = token;
    }

    public InfixExpression(Token token, IExpression left) {
        this.token = token;
        this.left = left;
    }

    public InfixExpression(Token token, IExpression left, string _operator) {
        this.token = token;
        this.left = left;
        this._operator = _operator;
    }

    public InfixExpression(Token token, IExpression left, string _operator, IExpression right) {
        this.token = token;
        this.left = left;
        this._operator = _operator;
        this.right = right;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        StringBuilder builder = new StringBuilder()
            .Append('(')
            .Append(left.String())
            .Append(" " + _operator + " ")
            .Append(right.String())
            .Append(')');
        return builder.ToString();
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public IExpression Left {
        get => left;
        set => left = value;
    }

    public string Operator {
        get => _operator;
        set => _operator = value;
    }

    public IExpression Right {
        get => right;
        set => right = value;
    }
}

public class IfExpression : IExpression, ITokenNode {
    private Token token;  // The 'if' token.
    private IExpression condition;
    private BlockStatement consequence; // Series of statements under "if".
    
    /// <summary>
    /// Indices for alternativeConditions map correspond with alternatives statements.
    /// </summary>
    private IExpression[] alternativeConditions;
    private BlockStatement[] alternatives; // Series of statements under "elif"s.
    
    private BlockStatement lastResort; // Series of statements under "else".

    public IfExpression(Token token) {
        this.token = token;
    }

    public IfExpression(Token token, IExpression condition, BlockStatement consequence) {
        this.token = token;
        this.condition = condition;
        this.consequence = consequence;
    }

    public IfExpression(Token token, IExpression condition, BlockStatement consequence, BlockStatement[] alternatives) {
        this.token = token;
        this.condition = condition;
        this.consequence = consequence;
        this.alternatives = alternatives;
    }

    public IfExpression(Token token, IExpression condition, BlockStatement consequence, IExpression[] alternativeConditions, BlockStatement[] alternatives, BlockStatement lastResort) {
        this.token = token;
        this.condition = condition;
        this.consequence = consequence;
        this.alternativeConditions = alternativeConditions;
        this.alternatives = alternatives;
        this.lastResort = lastResort;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        StringBuilder builder = new StringBuilder()
            .Append("如果")
            .Append(condition.String())
            .Append(' ')
            .Append('{')
            .Append(consequence.String())
            .Append('}');

        if (alternativeConditions != null) {
            for (var i = 0; i < alternativeConditions.Length; i++) {
                builder.Append("否則如果")
                    .Append(alternativeConditions[i].String())
                    .Append(' ')
                    .Append('{')
                    .Append(alternatives[i].String())
                    .Append('}');
            }
        }

        if (lastResort != null) {
            builder.Append("否則 ")
                .Append('{')
                .Append(lastResort.String())
                .Append('}');
        }

        return builder.ToString();
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public IExpression Condition {
        get => condition;
        set => condition = value;
    }

    public IExpression[] AlternativeConditions {
        get => alternativeConditions;
        set => alternativeConditions = value;
    }

    public BlockStatement Consequence {
        get => consequence;
        set => consequence = value;
    }

    public BlockStatement[] Alternatives {
        get => alternatives;
        set => alternatives = value;
    }

    public BlockStatement LastResort {
        get => lastResort;
        set => lastResort = value;
    }
}

/// <summary>
/// LetStatements: for (let i = 0, let j = 1;....
/// ConditionalExpressions: for (...; i < a, j > b; ...
/// ValueChangeStatements: for (...; ...; i++, j--)...
/// </summary>
public class ForLoopLiteral : IExpression, ITokenNode {
    private Token token;
    private LetStatement declareStatement;
    private IExpression conditionalExpression;
    private IStatement valueChangeStatement;
    private BlockStatement body;

    public ForLoopLiteral(Token token) {
        this.token = token;
    }

    public ForLoopLiteral(Token token, LetStatement declareStatement, IExpression conditionalExpression, IStatement valueChangeStatement, BlockStatement body) {
        this.token = token;
        this.declareStatement = declareStatement;
        this.conditionalExpression = conditionalExpression;
        this.valueChangeStatement = valueChangeStatement;
        this.body = body;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        StringBuilder builder = new StringBuilder();
        builder.Append(TokenLiteral())
            .Append('(')
            .Append(declareStatement?.String())
            .Append(conditionalExpression?.String())
            .Append(valueChangeStatement?.String())
            .Append(')')
            .Append('{')
            .Append(body.String())
            .Append('}');

        return builder.ToString();
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public LetStatement DeclareStatement {
        get => declareStatement;
        set => declareStatement = value;
    }

    public IExpression ConditionalExpression {
        get => conditionalExpression;
        set => conditionalExpression = value;
    }

    public IStatement ValueChangeStatement {
        get => valueChangeStatement;
        set => valueChangeStatement = value;
    }

    public BlockStatement Body {
        get => body;
        set => body = value;
    }
}

public class FunctionLiteral : IExpression, ITokenNode {
    private Token token; // The 'fn' token.
    private Identifier[] parameters;
    private BlockStatement body;

    public FunctionLiteral(Token token) {
        this.token = token;
    }

    public FunctionLiteral(Token token, Identifier[] parameters, BlockStatement body) {
        this.token = token;
        this.parameters = parameters;
        this.body = body;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        StringBuilder builder = new StringBuilder();

        List<string> _params = new List<string>(); 
        foreach (var parameter in parameters) {
            _params.Add(parameter.Declared());
        }

        builder.Append(TokenLiteral()).
            Append('(')
            .Append(string.Join(", ", _params))
            .Append(ReturnType == null ? ") " : "): " + ReturnType.String() + " ")
            .Append(body.String());
        
        return builder.ToString();
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public Identifier[] Parameters {
        get => parameters;
        set => parameters = value;
    }

    public BlockStatement Body {
        get => body;
        set => body = value;
    }

    /// <summary>The optional return type after the parameter list (<c>函式(n: 整數): 整數</c>).</summary>
    public TypeAnnotation? ReturnType { get; set; }

    /// <summary>Declared with <c>非同步</c> / <c>async</c>; such a literal is the argument of an <see cref="AsyncFunctionExpression"/>.</summary>
    public bool IsAsync { get; set; }
}

/// <summary><c>非同步 函式(...) { ... }</c> / <c>async function(...) { ... }</c>: the function literal passed to the runtime's
/// async builtin, which returns a function that runs the literal as its own task and gives a promise (承諾 / Promise)
/// of its result. Being a call, every pass over calls handles it; the builtin's name cannot be written in source.</summary>
public sealed class AsyncFunctionExpression : CallExpression {
    public const string Builtin = "async@";
    public AsyncFunctionExpression(Token token, FunctionLiteral function)
        : base(token, new Identifier(token, Builtin), new IExpression[] { function }) { function.IsAsync = true; }
    public FunctionLiteral Literal => (FunctionLiteral)Arguments[0];
    public override string String() => "async " + Literal.String();
}

/// <summary><c>等待 值</c> / <c>await value</c>: a call of the runtime's await builtin, which suspends the calling task until a
/// promise settles and gives its value (or fails with its reason); any other value is the result itself.</summary>
public sealed class AwaitExpression : CallExpression {
    public const string Builtin = "await@";
    public AwaitExpression(Token token, IExpression operand)
        : base(token, new Identifier(token, Builtin), new IExpression[] { operand }) { }
    public IExpression Operand => Arguments[0];
    public override string String() => "(await " + Operand?.String() + ")";
}

public class CallExpression : IExpression, ITokenNode {
    private Token token; // The '(' token.
    private IExpression function; // Identifier or FunctionLiteral.
    private IExpression[] arguments;

    public CallExpression(Token token) {
        this.token = token;
    }

    public CallExpression(Token token, IExpression function) {
        this.token = token;
        this.function = function;
    }

    public CallExpression(Token token, IExpression function, IExpression[] arguments) {
        this.token = token;
        this.function = function;
        this.arguments = arguments;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public virtual string String() {
        StringBuilder builder = new StringBuilder();

        List<string> args = new List<string>();
        for (int i = 0; i < arguments.Length; i++) {
            args.Add((ArgumentNames is { } names && names[i].Length > 0 ? names[i] + ": " : "") + arguments[i].String());
        }
        
        builder.Append(function.String())
            .Append('(')
            .Append(string.Join(", ", args))
            .Append(')');
        
        return builder.ToString();
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public IExpression Function {
        get => function;
        set => function = value;
    }

    public IExpression[] Arguments {
        get => arguments;
        set => arguments = value;
    }

    /// <summary>The name of each argument when any is named (<c>節點(a, 值: 3)</c>: a struct's fields or a function's
    /// parameters), the empty string for the positional ones before them; null when every argument is positional.</summary>
    public string[]? ArgumentNames { get; set; }
}

/// <summary>A struct type declaration: <c>結構 節點 { 左: 節點; 右: 節點; 值: 整數 }</c> /
/// <c>struct Node { left: Node; value: int }</c>. It binds the name to the struct type, which constructs values when
/// called. Fields may be annotated; struct-typed and untyped fields default to null.</summary>
/// <summary>The <c>匯出</c> / <c>export</c> keyword before a declaration, with the public name given as <c>匯出("name")</c>.</summary>
public sealed record ExportMark(Token Keyword, string? Name);

public class StructStatement : IStatement, ITokenNode {
    public Token Token { get; set; }
    public Identifier Name { get; set; } = null!;
    /// <summary>An optional second name of the same type (<c>結構 點, Point { ... }</c>).</summary>
    public Identifier? Alias { get; set; }
    public Identifier[] Fields { get; set; } = System.Array.Empty<Identifier>();
    /// <summary>Marked <c>匯出</c> / <c>export</c> for native library outputs; null otherwise.</summary>
    public ExportMark? Export { get; set; }
    public StructStatement(Token token) { Token = token; }
    public string TokenLiteral() => Token.Literal;
    public void StatementNode() { }
    public string String() => $"{Token.Literal} {Name.Value}{(Alias == null ? "" : ", " + Alias.Value)} {{ {string.Join("; ", Fields.Select(f => f.Declared()))} }}";

    /// <summary>The type's program-wide id: a hash of its declaration (name, fields and position), the same in every
    /// compilation of the same source, so annotations in other functions agree with the runtime type.</summary>
    public int Id {
        get {
            uint hash = 2166136261u;
            void Mix(string text) { foreach (char c in text) hash = (hash ^ c) * 16777619u; hash = (hash ^ 0xffff) * 16777619u; }
            Mix(Name.Value); foreach (var field in Fields) Mix(field.Declared()); Mix(Token.Start.ToString(System.Globalization.CultureInfo.InvariantCulture));
            return (int)(hash & 0x7fffff);
        }
    }
}

/// <summary>
///     This AbstractSyntaxTree node is going to be the root node of every AST our parser
/// produces. Every valid Monkey program is a series of statements. These statements are slice
/// of AST nodes that implement the IStatement interface.
/// </summary>
public class AbstractSyntaxTree : INode {
    private IStatement[] statements;

    public AbstractSyntaxTree(IStatement[] statements) {
        this.statements = statements;
    }

    public string TokenLiteral() {
        return (statements.Length > 0) ? statements[0].TokenLiteral() : "";
    }

    public string String() {
        StringBuilder builder = new StringBuilder();
        foreach (var statement in statements) {
            builder.Append(statement.String());
        }

        return builder.ToString();
    }

    public IStatement[] Statements {
        get => statements;
        set => statements = value;
    }
}

public class StringLiteral : IExpression, ITokenNode {
    private Token token;
    private string value;

    public StringLiteral() {
    }

    public StringLiteral(Token token, string value) {
        this.token = token;
        this.value = value;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        return token.Literal;
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public string Value {
        get => value;
        set => this.value = value;
    }
}

public class ArrayLiteral : IExpression, ITokenNode {
    private Token token;
    private IExpression[] elements;

    public ArrayLiteral(Token token) {
        this.token = token;
    }

    public ArrayLiteral(Token token, IExpression[] elements) {
        this.token = token;
        this.elements = elements;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        StringBuilder builder = new StringBuilder();

        List<string> _elements = new List<string>();
        foreach (var element in elements) {
            _elements.Add(element.String());
        }
        
        builder.Append('[')
            .Append(string.Join(", ", _elements))
            .Append(']');
        
        return builder.ToString();
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public IExpression[] Elements {
        get => elements;
        set => elements = value;
    }
}

public class IndexExpression : IExpression, ITokenNode {
    private Token token;
    private IExpression left;
    private IExpression index;

    public IndexExpression(Token token) {
        this.token = token;
    }

    public IndexExpression(Token token, IExpression left) {
        this.token = token;
        this.left = left;
    }

    public IndexExpression(Token token, IExpression left, IExpression index) {
        this.token = token;
        this.left = left;
        this.index = index;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        StringBuilder builder = new StringBuilder();
        builder.Append('(')
            .Append(left.String())
            .Append('[')
            .Append(index.String())
            .Append("])");

        return builder.ToString();
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public IExpression Left {
        get => left;
        set => left = value;
    }

    public IExpression Index {
        get => index;
        set => index = value;
    }
}

public class HashLiteral : IExpression, ITokenNode {
    private Token token;
    private Dictionary<IExpression, IExpression> pairs;

    public HashLiteral(Token token) {
        this.token = token;
    }

    public HashLiteral(Token token, Dictionary<IExpression, IExpression> pairs) {
        this.token = token;
        this.pairs = pairs;
    }

    public string TokenLiteral() {
        return token.Literal;
    }

    public string String() {
        StringBuilder builder = new StringBuilder();
        List<string> _pairs = new List<string>();
        foreach (var keyValuePair in pairs) {
            _pairs.Append(keyValuePair.Key.String() + ":" + keyValuePair.Value.String());
        }
        builder.Append('{')
            .Append(string.Join(", ", _pairs))
            .Append('}');

        return builder.ToString();
    }

    public void ExpressionNode() {
    }

    public Token Token {
        get => token;
        set => token = value;
    }

    public Dictionary<IExpression, IExpression> Pairs {
        get => pairs;
        set => pairs = value;
    }
}

/// <summary>Element types of optional annotations. The values are the runtime value tags (layout.def).</summary>
public enum ScalarType { Int = 1, Float = 2, Double = 3, Bool = 4, String = 5, /** 長整數 / long: annotation code 6, value tag 17. */ Long = 6 }

/// <summary>An optional type annotation, <c>name: type</c>: a scalar, an array of scalars (<c>整數[]</c> / <c>int[]</c>) or
/// an array of any values (<c>陣列</c> / <c>array</c>, element 0). Type names are recognized only in annotation position
/// and are not reserved words.</summary>
public sealed class TypeAnnotation {
    private static readonly Dictionary<string, ScalarType> Names = new(System.StringComparer.Ordinal) {
        { "整數", ScalarType.Int }, { "int", ScalarType.Int },
        { "浮點數", ScalarType.Float }, { "float", ScalarType.Float },
        { "雙精度", ScalarType.Double }, { "double", ScalarType.Double },
        { "布林", ScalarType.Bool }, { "bool", ScalarType.Bool },
        { "字串", ScalarType.String }, { "string", ScalarType.String },
        { "長整數", ScalarType.Long }, { "long", ScalarType.Long },
    };
    public static bool TryParseName(string name, out ScalarType type) => Names.TryGetValue(name, out type);
    /// <summary>The type of an array whose elements may be any values: <c>陣列</c> / <c>array</c>.</summary>
    public static bool IsArrayName(string name) => name is "陣列" or "array";

    public Token Token { get; }
    public ScalarType Element { get; }
    public bool IsArray { get; }
    public TypeAnnotation(Token token, ScalarType element, bool isArray) { Token = token; Element = element; IsArray = isArray; }
    /// <summary>A struct type's name (結構 / struct); its code is set when the TypeChecker resolves the name.</summary>
    public string? StructName { get; init; }
    public int StructCode { get; set; }

    /// <summary>Compact code shared with the Wasm emitter and runtime checks: the element tag, plus 16 for arrays, or a
    /// struct type's 32 | id &lt;&lt; 6.</summary>
    public int Code => StructName != null ? StructCode : (int)Element | (IsArray ? 16 : 0);
    public string String() => Token.Literal + (IsArray && Element != 0 && StructName == null ? "[]" : "");
}

}
