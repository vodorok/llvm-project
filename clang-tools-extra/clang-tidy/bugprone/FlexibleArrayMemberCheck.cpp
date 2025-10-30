//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "FlexibleArrayMemberCheck.h"
#include "../utils/Matchers.h"
#include "../utils/OptionsUtils.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/ASTMatchers/ASTMatchers.h"
#include "clang/AST/Type.h"
#include "clang/AST/ExprCXX.h"
#include "clang/Basic/DiagnosticIDs.h"
#include <string>
#include <utility>

using namespace clang::ast_matchers;
using namespace clang::ast_matchers::internal;

namespace clang::tidy::bugprone {

namespace {

// Matches flexible array members (arrays with zero size)
AST_MATCHER(FieldDecl, isFlexibleArrayMember) {
  const auto *ArrayType = dyn_cast<clang::ArrayType>(Node.getType());
  if (ArrayType) {
    return ArrayType->isIncompleteArrayType();
  }
  return false;
}

// Matches stack-allocated variables
AST_MATCHER(VarDecl, isStackAllocated) {
  return Node.hasGlobalStorage() == false && Node.isStaticDataMember() == false;
}

} // namespace

FlexibleArrayMemberCheck::FlexibleArrayMemberCheck(llvm::StringRef Name,
                                                   ClangTidyContext *Context)
    : ClangTidyCheck(Name, Context) {}

void FlexibleArrayMemberCheck::storeOptions(ClangTidyOptions::OptionMap &Opts) {
  // No options to store
}

void FlexibleArrayMemberCheck::registerMatchers(MatchFinder *Finder) {
  auto FlexibleRecord =
      recordDecl(has(fieldDecl(isFlexibleArrayMember()))).bind("record-decl");

  // Helper matcher that binds a dereferenced pointer expression under a given
  // identifier.
  auto DerefPointer = [](const char *Id) {
    return ignoringParenImpCasts(unaryOperator(
        hasOperatorName("*"),
        hasUnaryOperand(ignoringParenImpCasts(expr().bind(Id)))));
  };

  auto StackAllocatedRecord =
      varDecl(isStackAllocated(),
              hasType(recordType(hasDeclaration(FlexibleRecord))))
          .bind("stack-var");

  Finder->addMatcher(
      arraySubscriptExpr(
          hasBase(ignoringParenImpCasts(
              memberExpr(
                  unless(isArrow()),
                  hasDeclaration(fieldDecl(isFlexibleArrayMember())
                                     .bind("flexible-field")),
                  hasObjectExpression(
                      ignoringParenImpCasts(declRefExpr(to(StackAllocatedRecord))))))))
          .bind("flexible-access"),
      this);

  const auto FlexibleCopy =
      binaryOperator(isAssignmentOperator(), hasLHS(DerefPointer("flex-copy-target")),
                     hasRHS(DerefPointer("flex-copy-source")))
          .bind("flexible-copy");

  const auto FlexibleCopyCall =
      cxxOperatorCallExpr(hasOverloadedOperatorName("="),
                          hasArgument(0, DerefPointer("flex-copy-target")),
                          hasArgument(1, DerefPointer("flex-copy-source")))
          .bind("flexible-copy-call");

  Finder->addMatcher(FlexibleCopy, this);
  Finder->addMatcher(FlexibleCopyCall, this);
}

void FlexibleArrayMemberCheck::check(const MatchFinder::MatchResult &Result) {
  const auto *Access =
      Result.Nodes.getNodeAs<ArraySubscriptExpr>("flexible-access");
  if (Access) {
    const auto *Field = Result.Nodes.getNodeAs<FieldDecl>("flexible-field");
    const auto *Var = Result.Nodes.getNodeAs<VarDecl>("stack-var");
    const auto *Record = Result.Nodes.getNodeAs<RecordDecl>("record-decl");

    if (!Field || !Var || !Record)
      return;

    const std::string RecordName = Record->getNameAsString();
    const std::string FieldName = Field->getNameAsString();
    const std::string VarName = Var->getNameAsString();

    std::string QualifiedMember =
        RecordName.empty() ? FieldName : (RecordName + "." + FieldName);

    diag(Access->getExprLoc(),
         "flexible array member '%0' accessed on stack-allocated instance '%1'; "
         "this is undefined behavior. Consider using dynamic allocation or a "
         "fixed-size array.")
        << QualifiedMember << (VarName.empty() ? "<unnamed>" : VarName);

    diag(Field->getLocation(), "flexible array member declared here",
         DiagnosticIDs::Note);
    return;
  }

  const auto *Copy =
      Result.Nodes.getNodeAs<BinaryOperator>("flexible-copy");
  const auto *CopyCall =
      Result.Nodes.getNodeAs<CXXOperatorCallExpr>("flexible-copy-call");
  if (!Copy && !CopyCall)
    return;

  const auto *TargetExpr =
      Result.Nodes.getNodeAs<Expr>("flex-copy-target");
  const auto *SourceExpr =
      Result.Nodes.getNodeAs<Expr>("flex-copy-source");
  if (!TargetExpr || !SourceExpr)
    return;

  auto GetFlexibleField = [](const Expr *PtrExpr)
                              -> std::pair<const RecordDecl *, const FieldDecl *> {
    QualType QT = PtrExpr->getType();
    if (QT.isNull())
      return {nullptr, nullptr};

    QT = QT.getCanonicalType();
    const auto *PT = QT->getAs<PointerType>();
    if (!PT)
      return {nullptr, nullptr};

    const auto *RT = PT->getPointeeType()->getAs<RecordType>();
    if (!RT)
      return {nullptr, nullptr};

    const auto *RD = RT->getDecl();
    const FieldDecl *FlexibleField = nullptr;
    for (const auto *F : RD->fields()) {
      if (const auto *AT = dyn_cast<clang::ArrayType>(F->getType());
          AT && AT->isIncompleteArrayType()) {
        FlexibleField = F;
        break;
      }
    }
    return {RD, FlexibleField};
  };

  auto [TargetRecord, TargetField] = GetFlexibleField(TargetExpr);
  if (!TargetRecord || !TargetField)
    return;

  auto [SourceRecord, SourceField] = GetFlexibleField(SourceExpr);
  if (!SourceRecord || SourceRecord->getCanonicalDecl() !=
                           TargetRecord->getCanonicalDecl())
    return;

  const FieldDecl *FlexibleField = TargetField;
  for (const auto *F : TargetRecord->fields()) {
    if (const auto *AT = dyn_cast<clang::ArrayType>(F->getType());
        AT && AT->isIncompleteArrayType()) {
      FlexibleField = F;
      break;
    }
  }

  if (!FlexibleField)
    return;

  const std::string CopyRecordName = TargetRecord->getNameAsString();
  const SourceLocation DiagLoc =
      Copy ? Copy->getOperatorLoc() : CopyCall->getOperatorLoc();
  diag(DiagLoc,
       "copying object of type '%0' by assignment ignores the "
       "flexible array member; the trailing contents are not copied")
      << (CopyRecordName.empty() ? "<anonymous>" : CopyRecordName);

  diag(FlexibleField->getLocation(), "flexible array member declared here",
       DiagnosticIDs::Note);
}

} // namespace clang::tidy::bugprone
