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
#include "clang/Basic/DiagnosticIDs.h"
#include <string>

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
}

void FlexibleArrayMemberCheck::check(const MatchFinder::MatchResult &Result) {
  const auto *Access =
      Result.Nodes.getNodeAs<ArraySubscriptExpr>("flexible-access");
  if (!Access)
    return;

  const auto *Field =
      Result.Nodes.getNodeAs<FieldDecl>("flexible-field");
  const auto *Var =
      Result.Nodes.getNodeAs<VarDecl>("stack-var");
  const auto *Record =
      Result.Nodes.getNodeAs<RecordDecl>("record-decl");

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
}

} // namespace clang::tidy::bugprone
